#include "data_processor.h"

#include <cmath>
#include <QtConcurrent/QtConcurrentRun>
#include <QMetaObject>
#include <QEventLoop>
#include <QScopeGuard>
#include <QDebug>
#include <QtGlobal>
#include <cmath>
#include "bt_worker.h"
#include "compute_worker.h"
#include "dataset.h"
#include "data_processor_defs.h"


inline void markTilesBySource(TileMap& tiles, DataSource src)
{
    UpdateHint hint = UpdateHint::kUndefined;
    if (src == DataSource::kCalculation) {
        hint = UpdateHint::kAddOrUpdateTexture; // гарантированно обновить/создать текстуру
    } 
    else {
        hint = UpdateHint::kUndefined;          // кэш/БД: текстуру не трогаем
    }

    //const bool updated = (hint != UpdateHint::kUndefined);
    for (auto it = tiles.begin(); it != tiles.end(); ++it) {
        it.value().setUpdateHint(hint);
        //it.value().setIsUpdated(updated); // на всякий случай держим синхрон
    }
}

// static TileDiff diffTiles(const QSet<TileKey>& prev, const QSet<TileKey>& curr)
// {
//     TileDiff d;

//     d.stayed = prev;
//     d.stayed.intersect(curr);

//     d.added = curr;
//     d.added.subtract(prev);

//     d.removed = prev;
//     d.removed.subtract(curr);

//     return d;
// }

static inline uint32_t toMask(WorkSet s){ return static_cast<uint32_t>(s); }

DataProcessor::DataProcessor(QObject *parent, Dataset* datasetPtr)
    : QObject(parent),
    datasetPtr_(datasetPtr),
    worker_(nullptr),
    btWorker_(nullptr),
    state_(DataProcessorType::kUndefined),
    chartsCounter_(0),
    bottomTrackCounter_(0),
    epochCounter_(0),
    positionCounter_(0),
    attitudeCounter_(0),
    updateBottomTrackFromScene3d_(false),
    updateBottomTrackFromSettings_(false),
    updateBottomTrack_(false),
    updateSurface_(false),
    updateIsobaths_(false),
    updateMosaic_(false),
    isOpeningFile_(false),
    bottomTrackWindowCounter_(0),
    mosaicCounter_(0),
    tileResolution_(defaultTileResolution),
    surfaceEdgeLimitDirty_(false),
    bottomTrackFullRecalcPending_(false),
    pendingIsobathsWork_(false),
    cancelRequested_(false),
    shuttingDown_(false),
    suppressResults_(false),
    resetInProgress_(false),
    jobRunning_(false),
    nextRunPending_(false),
    requestedMask_(0),
    btBusy_(false),
    hotCache_(hotCacheMaxSize_, hotCacheMinSize_),
    dbReader_(nullptr),
    dbReaderInWork_(false),
    dbWriter_(nullptr),
    engineVer_(1),
    surfaceZoomChangedPending_(false),
    dbIsReady_(false),
    prefetchTick_(0),
    lastVisTilesZoom_(0),
    lastDataZoomIndx_(0)
{
    qRegisterMetaType<WorkBundle>("WorkBundle");
    qRegisterMetaType<DataProcessorType>("DataProcessorType");
    qRegisterMetaType<DatasetChannel>("DatasetChannel");
    qRegisterMetaType<ChannelId>("ChannelId");
    qRegisterMetaType<BottomTrackParam>("BottomTrackParam");
    qRegisterMetaType<BottomTrackUpdate>("BottomTrackUpdate");
    qRegisterMetaType<QVector<BottomTrackUpdate>>("QVector<BottomTrackUpdate>");
    qRegisterMetaType<QVector<IsobathUtils::LabelParameters>>("QVector<IsobathUtils::LabelParameters>");
    qRegisterMetaType<TileMap>("TileMap");
    qRegisterMetaType<Dataset*>("Dataset*");
    qRegisterMetaType<std::uint8_t>("std::uint8_t");
    qRegisterMetaType<std::vector<uint8_t>>("std::vector<uint8_t>");
    qRegisterMetaType<QSet<TileKey>>("QSet<TileKey>");
    qRegisterMetaType<QVector<int>>("QVector<int>");
    qRegisterMetaType<SurfaceExportSnapshotPtr>("SurfaceExportSnapshotPtr");

    hotCache_.setDataProcessorPtr(this);

    pendingWorkTimer_.setParent(this);
    pendingWorkTimer_.setSingleShot(true);
    pendingWorkTimer_.setInterval(333);
    connect(&pendingWorkTimer_, &QTimer::timeout, this, &DataProcessor::runCoalescedWork);

    cameraRectCoalesceTimer_.setParent(this);
    cameraRectCoalesceTimer_.setSingleShot(true);
    cameraRectCoalesceTimer_.setInterval(8);
    connect(&cameraRectCoalesceTimer_, &QTimer::timeout, this, [this]() {
        if (shuttingDown_.load() || !cameraRectPending_) {
            return;
        }

        const QRectF rect = pendingCameraRect_;
        cameraRectPending_ = false;
        cameraRectProcessing_ = true;
        onSendDataRectRequest(rect.left(), rect.top(), rect.right(), rect.bottom());
        cameraRectProcessing_ = false;

        if (cameraRectPending_ && !cameraRectCoalesceTimer_.isActive()) {
            cameraRectCoalesceTimer_.start();
        }
    });

    worker_ = new ComputeWorker(this, datasetPtr_);
    worker_->setDatasetPtr(datasetPtr_);

    worker_->moveToThread(&computeThread_);

    connect(worker_, &ComputeWorker::jobFinished,          this, &DataProcessor::onWorkerFinished,      Qt::QueuedConnection);

    computeThread_.setObjectName("ComputeWorkerThread");
    computeThread_.start();

    btWorker_ = new BtWorker(this, datasetPtr_);
    btWorker_->moveToThread(&btThread_);

    connect(btWorker_, &BtWorker::bottomTrackStarted,  this, &DataProcessor::onBottomTrackStarted,  Qt::QueuedConnection);
    connect(btWorker_, &BtWorker::bottomTrackFinished, this, &DataProcessor::onBottomTrackFinished, Qt::QueuedConnection);

    btThread_.setObjectName("BtWorkerThread");
    btThread_.start();
}

DataProcessor::~DataProcessor()
{
    if (!shuttingDown_.load()) {
        shutdown();
    }

    if (worker_) {
        if (computeThread_.isRunning()) {
            computeThread_.quit();
            computeThread_.wait();
        }
        delete worker_;
        worker_ = nullptr;
    }

    if (btWorker_) {
        if (btThread_.isRunning()) {
            btThread_.quit();
            btThread_.wait();
        }
        delete btWorker_;
        btWorker_ = nullptr;
    }
}

void DataProcessor::setDatasetPtr(Dataset *datasetPtr)
{
    datasetPtr_ = datasetPtr;

    QMetaObject::invokeMethod(worker_,   "setDatasetPtr", Qt::QueuedConnection, Q_ARG(Dataset*, datasetPtr_));
    QMetaObject::invokeMethod(btWorker_, "setDatasetPtr", Qt::QueuedConnection, Q_ARG(Dataset*, datasetPtr_));
    updateDatasetSpatialIndexingState();
}

void DataProcessor::setSuppressResults(bool state) noexcept
{
    const bool wasSuppressed = suppressResults_.load();
    suppressResults_.store(state);
    if (state) {
        notifyPrefetchProgress();
        return;
    }
    if (wasSuppressed) {
        startTimerIfNeeded();
    }
}

void DataProcessor::updateIdle()
{
    const bool job   = jobRunning_.load();
    const bool timer = pendingWorkTimer_.isActive();
    const bool idle  = !job && !btBusy_ && !timer;

    QVariantMap activity;
    activity[QStringLiteral("idle")]            = idle;
    activity[QStringLiteral("jobRunning")]      = job;
    activity[QStringLiteral("btBusy")]          = btBusy_;
    activity[QStringLiteral("timerActive")]     = timer;
    activity[QStringLiteral("nextRunPending")]  = nextRunPending_.load();
    activity[QStringLiteral("suppressResults")] = suppressResults_.load();
    activity[QStringLiteral("resetInProgress")] = resetInProgress_.load();
    activity[QStringLiteral("state")]           = static_cast<int>(state_);
    if (activity != lastActivity_) {
        lastActivity_ = activity;
        emit activityChanged(activity);
    }

    if (idle == lastIdle_) {
        return;
    }
    lastIdle_ = idle;
    emit idleChanged(idle);
}

void DataProcessor::prepareForFileClose(int timeoutMs)
{
    auto idleGuard = qScopeGuard([this] { updateIdle(); });
    if (timeoutMs < 0) {
        timeoutMs = 0;
    }

    suppressResults_.store(true);
    pendingWorkTimer_.stop();
    requestCancel();
    notifyPrefetchProgress();

    if (!jobRunning_.load() && !btBusy_) {
        return;
    }

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(worker_,   &ComputeWorker::jobFinished,         &loop, &QEventLoop::quit);
    QObject::connect(btWorker_, &BtWorker::bottomTrackFinished,      &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);

    while ((jobRunning_.load() || btBusy_) && timer.isActive()) {
        loop.exec();
    }
}

void DataProcessor::setBottomTrackPtr(BottomTrack *bottomTrackPtr)
{
    QMetaObject::invokeMethod(worker_, "setBottomTrackPtr", Qt::QueuedConnection, Q_ARG(BottomTrack*, bottomTrackPtr));
}

void DataProcessor::clearProcessing(DataProcessorType procType)
{
    // TODO

    requestCancel();

    switch (procType) {
    case DataProcessorType::kUndefined:   clearAllProcessings();        emit allProcessingCleared();         break;
    case DataProcessorType::kBottomTrack: clearBottomTrackProcessing(); emit bottomTrackProcessingCleared(); break;
    case DataProcessorType::kIsobaths:    clearIsobathsProcessing();    emit isobathsProcessingCleared();    break;
    case DataProcessorType::kMosaic:      clearMosaicProcessing();      emit mosaicProcessingCleared();      break;
    case DataProcessorType::kSurface:     clearSurfaceProcessing();     emit surfaceProcessingCleared();     break;
    default: break;
    }

    // prefetch db
    clearDbNotFoundCache();
    prefetchTick_ = 0;

    chartsCounter_ = 0;
    bottomTrackCounter_ = 0;
    epochCounter_ = 0;
    positionCounter_ = 0;
    attitudeCounter_ = 0;
    mosaicCounter_ = 0;

    tileEpochIndxsByZoom_.clear();
    tileEpochIndxsByZoom_.shrink_to_fit();
    surfaceTaskEpochIndxsByZoom_.clear();
    surfaceManualEpochIndxsByZoom_.clear();
    mosaicTaskEpochIndxsByZoom_.clear();
    mosaicInFlightIndxs_.clear();

    postState(DataProcessorType::kUndefined); //
}

void DataProcessor::resetProcessingPipeline()
{
    auto idleGuard = qScopeGuard([this] { updateIdle(); });
    if (resetInProgress_.exchange(true)) {
        return;
    }

    // Prevent scheduling of new work while reset drains active surface/mosaic jobs.
    pendingWorkTimer_.stop();
    cameraRectCoalesceTimer_.stop();
    requestedMask_.store(0);
    nextRunPending_.store(false);
    if (jobRunning_.load() && !btBusy_) {
        requestCancel();
    }

    tryFinalizeResetProcessing();
}

void DataProcessor::tryFinalizeResetProcessing()
{
    auto idleGuard = qScopeGuard([this] { updateIdle(); });
    if (!resetInProgress_.load()) {
        return;
    }

    if (jobRunning_.load()) {
        return;
    }

    // Reset only surface/mosaic/isobaths pipeline and caches.
    // Bottom-track data/processing must stay untouched.
    pendingWorkTimer_.stop();
    cameraRectCoalesceTimer_.stop();
    requestedMask_.store(0);
    nextRunPending_.store(false);
    cancelRequested_.store(false);

    pendingSurfaceIndxs_.clear();
    pendingMosaicIndxs_.clear();
    mosaicInFlightIndxs_.clear();
    clearIsobathsProcessing();
    clearSurfaceProcessing();
    clearMosaicProcessing();

    hotCache_.clear();
    renderedKeys_.clear();
    dbPendingKeys_.clear();
    dbInWorkKeys_.clear();
    dbReaderInWork_ = false;
    clearDbNotFoundCache();

    // Reset worker-side surface/mosaic context (including mesh cache), not bottom-track.
    QMetaObject::invokeMethod(worker_, "clearSurfaceMosaicContext", Qt::BlockingQueuedConnection);
    QMetaObject::invokeMethod(worker_, "setVisibleTileKeys", Qt::BlockingQueuedConnection,
                              Q_ARG(QSet<TileKey>, QSet<TileKey>()));

    closeDB();

    state_ = DataProcessorType::kUndefined;
    postState(DataProcessorType::kUndefined);
    emit surfaceProcessingCleared();
    emit mosaicProcessingCleared();
    emit isobathsProcessingCleared();

    resetInProgress_.store(false);
}

void DataProcessor::setRealtimePaused(bool paused)
{
    if (realtimePaused_ == paused) {
        return;
    }
    realtimePaused_ = paused;
    applyUpdateBottomTrackSourceState(wantedBottomTrackScene3d_ && !paused, false);
    applyUpdateBottomTrackSourceState(wantedBottomTrackSettings_ && !paused, true);
    applyUpdateSurface(wantedSurface_ && !paused);
    applyUpdateIsobaths(wantedIsobaths_ && !paused);
    applyUpdateMosaic(wantedMosaic_ && !paused);
}

void DataProcessor::setUpdateBottomTrackSourceState(bool state, bool fromSettings)
{
    if (fromSettings) {
        wantedBottomTrackSettings_ = state;
    }
    else {
        wantedBottomTrackScene3d_ = state;
    }
    applyUpdateBottomTrackSourceState(state && !realtimePaused_, fromSettings);
}

void DataProcessor::setUpdateSurface(bool state)
{
    wantedSurface_ = state;
    applyUpdateSurface(state && !realtimePaused_);
}

void DataProcessor::setUpdateIsobaths(bool state)
{
    wantedIsobaths_ = state;
    applyUpdateIsobaths(state && !realtimePaused_);
}

void DataProcessor::setUpdateMosaic(bool state)
{
    wantedMosaic_ = state;
    applyUpdateMosaic(state && !realtimePaused_);
}

void DataProcessor::setUpdateBottomTrack(bool state)
{
    setUpdateBottomTrackSourceState(state, false);
}

void DataProcessor::setUpdateBottomTrackFromSettings(bool state)
{
    setUpdateBottomTrackSourceState(state, true);
}

void DataProcessor::applyUpdateBottomTrackSourceState(bool state, bool fromSettings)
{
    if (fromSettings) {
        updateBottomTrackFromSettings_ = state;
    }
    else {
        updateBottomTrackFromScene3d_ = state;
    }

    updateBottomTrack_ = updateBottomTrackFromScene3d_ || updateBottomTrackFromSettings_;
    updateDatasetSpatialIndexingState();

    if (resetInProgress_.load()) {
        return;
    }

    if ((updateBottomTrack_ || updateSurface_ || updateIsobaths_ || updateMosaic_) && !pendingSurfaceIndxs_.empty()) {
        scheduleLatest(WorkSet(WF_Surface));
    }
}

void DataProcessor::applyUpdateSurface(bool state)
{
    const bool wasSurface = updateSurface_;
    updateSurface_ = state;
    updateDatasetSpatialIndexingState();

    if (resetInProgress_.load()) {
        return;
    }

    if (updateSurface_ && !wasSurface) {
        surfaceCameraPassPending_ = true;
        if (!lastVisTileKeys_.isEmpty()) {
            QMetaObject::invokeMethod(worker_, "setVisibleTileKeys", Qt::QueuedConnection, Q_ARG(QSet<TileKey>, lastVisTileKeys_));
        }

        int zoom = lastVisTilesZoom_;
        if (!isValidZoomIndx(zoom)) {
            zoom = lastDataZoomIndx_;
        }
        if (zoom <= 0) {
            zoom = zoomFromMpp(tileResolution_);
        }
        if (zoom > 0) {
            auto& processedSurface = surfaceTaskEpochIndxsByZoom_[zoom];
            const auto& manualPending = surfaceManualEpochIndxsByZoom_[zoom];

            auto isPendingAnyType = [this](int idx) -> bool {
                return pendingSurfaceIndxs_.contains(qMakePair('0', idx)) ||
                       pendingSurfaceIndxs_.contains(qMakePair('1', idx)) ||
                       pendingSurfaceIndxs_.contains(qMakePair('2', idx));
            };

            bool addedVisibleSeeds = false;
            const QSet<int> visibleSurfaceEpochs = collectVisibleSurfaceEpochsSet(zoom);
            for (int idx : std::as_const(visibleSurfaceEpochs)) {
                if (processedSurface.contains(idx) || manualPending.contains(idx) || isPendingAnyType(idx)) {
                    continue;
                }
                pendingSurfaceIndxs_.insert(qMakePair('0', idx));
                addedVisibleSeeds = true;
            }

            // Bootstrap fallback: if visible mapping is not ready yet, force triangulation refresh
            // from currently known bottom-track vertices (single toggle-time operation).
            if (!addedVisibleSeeds && !vertIndxsFromBottomTrack_.isEmpty()) {
                for (int idx : std::as_const(vertIndxsFromBottomTrack_)) {
                    if (isPendingAnyType(idx)) {
                        continue;
                    }
                    pendingSurfaceIndxs_.insert(qMakePair('2', idx));
                }
            }
        }
        onCameraMoved();
        scheduleLatest(WorkSet(WF_Surface));
    }
    if (!updateSurface_) {
        surfaceCameraPassPending_ = false;
    }
}

void DataProcessor::applyUpdateIsobaths(bool state)
{
    updateIsobaths_ = state;
    updateDatasetSpatialIndexingState();

    if (resetInProgress_.load()) {
        return;
    }

    if (updateIsobaths_) {
        scheduleLatest(WorkSet(WF_Isobaths));
    }
}

void DataProcessor::applyUpdateMosaic(bool state)
{
    const bool wasMosaic = updateMosaic_;
    updateMosaic_ = state;
    updateDatasetSpatialIndexingState();

    if (resetInProgress_.load()) {
        return;
    }

    //return;

    if (updateMosaic_) {
        if (!wasMosaic) {
            pendingMosaicIndxs_.clear();
            mosaicInFlightIndxs_.clear();
            mosaicBootstrapPending_ = true;
        }

        if (hotCache_.checkAnyTileForZoom(lastDataZoomIndx_)) {
            pumpVisible();
        }
        else {
            if (dbIsReady_) {
                emit dbCheckAnyTileForZoom(lastDataZoomIndx_);
            }
        }
        onCameraMoved();

        if (!wasMosaic && !epIndxsFromBottomTrack_.isEmpty()) {
            const bool hadPending = !pendingMosaicIndxs_.isEmpty();
            for (int ep : std::as_const(epIndxsFromBottomTrack_)) {
                pendingMosaicIndxs_.insert(ep);
            }
            if (!hadPending) {
                scheduleLatest(WorkSet(WF_Mosaic));
            }
        }
    }
    else {
        pendingMosaicIndxs_.clear();
        mosaicInFlightIndxs_.clear();
        mosaicBootstrapPending_ = false;
        pendingIsobathsWork_ = true; // мозаика могла изменить поверхность
        scheduleLatest(WorkSet(WF_Isobaths));
    }
}

void DataProcessor::setIsOpeningFile(bool state)
{
    const bool openingFinished = isOpeningFile_ && !state;
    isOpeningFile_ = state;
    updateDatasetSpatialIndexingState();

    updateDataProcType();

    if (openingFinished) {
        tryScheduleAutoBottomTrack(chartsCounter_);
    }
}

void DataProcessor::onCameraMoved()
{
    if (resetInProgress_.load()) {
        return;
    }

    if (!updateMosaic_ && !updateSurface_) {
        return;
    }

    if (!lastVisTileKeys_.isEmpty()) {
        mosaicBootstrapPending_ = false;
    }

    // Keep already queued mosaic epochs (e.g. from realtime bottom-track updates).
    // Camera movement should only add visible work, not drop pending work.
    //if (updateSurface_) {
    //    pendingSurfaceIndxs_.clear();
    //}
    //if (updateIsobaths_) {
    //    updateIsobaths_ = false;
    //}

    int zoom = lastVisTilesZoom_;
    if (!isValidZoomIndx(zoom)) {
        zoom = lastDataZoomIndx_;
    }
    if (zoom <= 0) {
        zoom = zoomFromMpp(tileResolution_);
    }

    const QSet<int> visibleSurfaceEpochs = collectVisibleSurfaceEpochsSet(zoom);
    const QSet<int> visibleMosaicEpochs  = updateMosaic_ ? collectEpochsForTilesSet(zoom, lastVisTileKeys_) : QSet<int>();

    const int mosaicLowAllowed = (activeZeroing_ && mosaicFakeCoordsLastN_ > 0)
        ? std::max(0, mosaicCounter_ - mosaicFakeCoordsLastN_ + 1)
        : 0;

    if (updateMosaic_ && !pendingMosaicIndxs_.isEmpty() && !lastVisTileKeys_.isEmpty()) {
        // Keep mosaic queue focused on current viewport to avoid processing stale backlog
        // accumulated during rapid camera moves.
        QSet<int> filteredPending;
        filteredPending.reserve(qMin(pendingMosaicIndxs_.size(), visibleMosaicEpochs.size()));
        for (int idx : std::as_const(pendingMosaicIndxs_)) {
            if (visibleMosaicEpochs.contains(idx) && idx >= mosaicLowAllowed) {
                filteredPending.insert(idx);
            }
        }
        pendingMosaicIndxs_.swap(filteredPending);
    }

    auto& processedSurface = surfaceTaskEpochIndxsByZoom_[zoom];
    auto& processedMosaic = mosaicTaskEpochIndxsByZoom_[zoom];

    bool addedSurface = false;
    bool addedMosaic = false;
    const bool needCameraPass = updateSurface_ && surfaceCameraPassPending_;

    for (int itm : std::as_const(visibleSurfaceEpochs)) {
        const QPair<char, int> pair('0', itm);
        if (!processedSurface.contains(itm) && !pendingSurfaceIndxs_.contains(pair)) {
            pendingSurfaceIndxs_.insert(pair);
            addedSurface = true;
        }
    }

    if (updateMosaic_) {
        for (int itm : std::as_const(visibleMosaicEpochs)) {
            if (itm < mosaicLowAllowed) {
                continue;
            }
            if (!processedMosaic.contains(itm) && !pendingMosaicIndxs_.contains(itm)) {
                pendingMosaicIndxs_.insert(itm);
                addedMosaic = true;
            }
        }
    }

    if (!addedSurface && !addedMosaic && !needCameraPass) {
        return;
    }

    WorkSet mask = WF_None;
    if (addedSurface || needCameraPass) {
        mask |= WF_Surface;
    }
    if (addedMosaic) {
        mask |= WF_Mosaic;
    }
    if (toMask(mask) != 0) {
        scheduleLatest(mask);
    }
}

void DataProcessor::onChartsAdded(uint64_t indx)
{
    chartsCounter_ = indx;
    // Fallback trigger: charts may appear after epochs, when channels list becomes available.
    tryScheduleAutoBottomTrack(indx);
}

void DataProcessor::tryScheduleAutoBottomTrack(uint64_t indx)
{
    Q_UNUSED(indx);
    if (resetInProgress_.load()) {
        return;
    }

    if (isOpeningFile_) {
        return;
    }

    if (!(updateMosaic_ || updateSurface_ || updateBottomTrack_)) {
        return;
    }

    auto btP = datasetPtr_->getBottomTrackParam();
    const int windowSize = btP.windowSize;
    if (windowSize <= 0) {
        return;
    }

    const int datasetSize = datasetPtr_ ? datasetPtr_->sizeThreadSafe() : 0;
    if (datasetSize <= 0) {
        return;
    }

    const bool fileLoaded = datasetState_ == static_cast<int>(Dataset::DatasetState::kFile);
    const int availableEpochs = datasetSize;
    const int availableCharts = fileLoaded ? datasetSize : static_cast<int>(chartsCounter_) + 1;
    const int currTo = std::min(availableEpochs, availableCharts);

    if (currTo < windowSize) {
        return;
    }

    if (currTo <= bottomTrackWindowCounter_) {
        return;
    }

    if (btBusy_) {
        return;
    }

    const int prevTo = std::clamp(bottomTrackWindowCounter_, 0, currTo);
    btP.indexFrom = std::max(0, prevTo - windowSize);
    btP.indexTo   = currTo;

    const auto channels = datasetPtr_->channelsList();
    if (channels.isEmpty()) {
        return;
    }

    const DatasetChannel& ch1 = channels[0];
    const DatasetChannel ch2 = (channels.size() >= 2) ? channels[1] : DatasetChannel();

    btBusy_ = true;
    updateIdle();

    QMetaObject::invokeMethod(btWorker_, "bottomTrackProcessing", Qt::QueuedConnection,
                              Q_ARG(DatasetChannel, ch1),
                              Q_ARG(DatasetChannel, ch2),
                              Q_ARG(BottomTrackParam, btP),
                              Q_ARG(bool, false),/*manual*/
                              Q_ARG(bool, false)/*redrawAll*/);
    bottomTrackWindowCounter_ = currTo;
}

void DataProcessor::onBottomTrack3DAdded(const QVector<int>& epIndxs, const QVector<int>& vertIndxs, bool isManual)
{
    //return;

    if (resetInProgress_.load()) {
        return;
    }

    if (epIndxs.isEmpty() || vertIndxs.isEmpty()) {
        return;
    }

    if (bottomTrackFullRecalcPending_) {
        surfaceTaskEpochIndxsByZoom_.clear();
        surfaceManualEpochIndxsByZoom_.clear();
        pendingSurfaceIndxs_.clear();
        mosaicTaskEpochIndxsByZoom_.clear();
        pendingMosaicIndxs_.clear();
        mosaicInFlightIndxs_.clear();
        vertIndxsFromBottomTrack_.clear();
        epIndxsFromBottomTrack_.clear();
        epochToBottomTrackVertIndx_.clear();
        bottomTrackFullRecalcPending_ = false;
    }

    QSet<int> changedEpochs;
    changedEpochs.reserve(epIndxs.size());
    for (int itm : epIndxs) {
        epIndxsFromBottomTrack_.insert(itm);
        changedEpochs.insert(itm);
    }

    if (!changedEpochs.isEmpty()) {
        constexpr int kBulkMosaicInvalidateThreshold = 4096;
        if (changedEpochs.size() >= kBulkMosaicInvalidateThreshold) {
            mosaicTaskEpochIndxsByZoom_.clear();
            pendingMosaicIndxs_.clear();
            mosaicInFlightIndxs_.clear();
        }
        else {
            for (auto it = mosaicTaskEpochIndxsByZoom_.begin(); it != mosaicTaskEpochIndxsByZoom_.end(); ++it) {
                auto& processed = it.value();
                for (int ep : std::as_const(changedEpochs)) {
                    processed.remove(ep);
                }
            }
            for (int ep : std::as_const(changedEpochs)) {
                pendingMosaicIndxs_.remove(ep);
                mosaicInFlightIndxs_.remove(ep);
            }
        }
    }

    for (int itm : vertIndxs) {
        vertIndxsFromBottomTrack_.insert(itm);
    }

    const int pairCount = qMin(epIndxs.size(), vertIndxs.size());
    for (int i = 0; i < pairCount; ++i) {
        epochToBottomTrackVertIndx_[epIndxs[i]] = vertIndxs[i];
    }

    for (int itm : vertIndxs) {
        // '2' = realtime update: raster only the triangles triangulation actually changed.
        pendingSurfaceIndxs_.insert(qMakePair(isManual ? '1' : '2', itm));
    }

    if (updateMosaic_ && !changedEpochs.isEmpty() && !lastVisTileKeys_.isEmpty()) {
        int zoom = lastVisTilesZoom_;
        if (!isValidZoomIndx(zoom)) {
            zoom = lastDataZoomIndx_;
        }
        if (zoom <= 0) {
            zoom = zoomFromMpp(tileResolution_);
        }

        if (zoom > 0) {
            const QSet<int> visibleEpochs = collectEpochsForTilesSet(zoom, lastVisTileKeys_);
            auto& processedMosaic = mosaicTaskEpochIndxsByZoom_[zoom];
            for (int ep : std::as_const(visibleEpochs)) {
                if (!changedEpochs.contains(ep) ||
                    processedMosaic.contains(ep) ||
                    pendingMosaicIndxs_.contains(ep) ||
                    mosaicInFlightIndxs_.contains(ep)) {
                    continue;
                }
                pendingMosaicIndxs_.insert(ep);
            }
        }
    }

    if (mosaicBootstrapPending_ && updateMosaic_) {
        onCameraMoved();
    }

    scheduleLatest(WorkSet(WF_All));
}

void DataProcessor::onEpochAdded(uint64_t indx)
{
    epochCounter_    = indx;
    tryScheduleAutoBottomTrack(indx);
}

void DataProcessor::onPositionAdded(uint64_t indx)
{
    positionCounter_ = indx;
}

void DataProcessor::onAttitudeAdded(uint64_t indx)
{
    attitudeCounter_ = indx;
}

void DataProcessor::onMosaicCanCalc(uint64_t indx)
{
    mosaicCounter_   = indx;

    // Pending mosaic epochs may be blocked only by horizon counter.
    // When counter advances, immediately retry scheduling.
    if (updateMosaic_ && !pendingMosaicIndxs_.isEmpty()) {
        scheduleLatest(WorkSet(WF_Mosaic));
    }
}

void DataProcessor::bottomTrackProcessing(const DatasetChannel &ch1, const DatasetChannel &ch2, const BottomTrackParam &p, bool manual, bool redrawAll)
{
    if (resetInProgress_.load()) {
        return;
    }

    if (btBusy_) {
        //qDebug() << "bt skip - busy";
        return;
    }

    if (redrawAll) {
        bottomTrackFullRecalcPending_ = true;
    }
    if (manual || redrawAll) {
        forceVisibleRefreshAfterBottomTrack_ = true;
    }

    QMetaObject::invokeMethod(btWorker_, "bottomTrackProcessing", Qt::QueuedConnection,
                              Q_ARG(DatasetChannel, ch1),
                              Q_ARG(DatasetChannel, ch2),
                              Q_ARG(BottomTrackParam, p),
                              Q_ARG(bool, manual),
                              Q_ARG(bool, redrawAll));
}

void DataProcessor::setBottomTrackZeroDepth(bool state)
{
    QMetaObject::invokeMethod(btWorker_, "setBottomTrackZeroDepth", Qt::QueuedConnection, Q_ARG(bool, state));
}

void DataProcessor::setSurfaceColorTableThemeById(int id)
{
    QMetaObject::invokeMethod(worker_, "setSurfaceThemeId", Qt::QueuedConnection, Q_ARG(int, id));
}

void DataProcessor::setSurfaceEdgeLimit(int val)
{
    QMetaObject::invokeMethod(worker_, "setSurfaceEdgeLimit", Qt::QueuedConnection, Q_ARG(float, float(val)));

    surfaceTaskEpochIndxsByZoom_.clear();
    surfaceManualEpochIndxsByZoom_.clear();
    surfaceEdgeLimitDirty_ = true;
    surfaceEdgeLimitUpdatedZooms_.clear();
    pendingSurfaceIndxs_.clear();
    pendingIsobathsWork_ = true;

    for (auto it = vertIndxsFromBottomTrack_.cbegin(); it != vertIndxsFromBottomTrack_.cend(); ++it) {
        pendingSurfaceIndxs_.insert(qMakePair('0', *it));
    }

    scheduleLatest(WorkSet(WF_All), /*replace*/true);
}

void DataProcessor::setExtraWidth(int val)
{
    QMetaObject::invokeMethod(worker_, "setSurfaceExtraWidth", Qt::QueuedConnection, Q_ARG(int, val));

    // REBUILD?
    //surfaceTaskEpochIndxsByZoom_.clear();
    //surfaceManualEpochIndxsByZoom_.clear();
    //pendingSurfaceIndxs_.clear();
    //pendingIsobathsWork_ = true;

    //for (auto it = vertIndxsFromBottomTrack_.cbegin(); it != vertIndxsFromBottomTrack_.cend(); ++it) {
    //    pendingSurfaceIndxs_.insert(qMakePair('0', *it));
    //}

    //scheduleLatest(WorkSet(WF_All), /*replace*/true);
}

void DataProcessor::setIsobathsLabelStepSize(float val)
{
    QMetaObject::invokeMethod(worker_, "setIsobathsLabelStepSize", Qt::QueuedConnection, Q_ARG(float, val));
}

void DataProcessor::setSurfaceIsobathsStepSize(float val)
{
    QMetaObject::invokeMethod(worker_, "setSurfaceIsobathsStepSize", Qt::QueuedConnection, Q_ARG(float, val));

    surfaceTaskEpochIndxsByZoom_.clear();
    surfaceManualEpochIndxsByZoom_.clear();
    pendingSurfaceIndxs_.clear();
    pendingIsobathsWork_ = true;

    for (auto it = vertIndxsFromBottomTrack_.cbegin(); it != vertIndxsFromBottomTrack_.cend(); ++it) {
        pendingSurfaceIndxs_.insert(qMakePair('0', *it));
    }

    scheduleLatest(WorkSet(WF_All), /*replace*/true);
}

void DataProcessor::setMosaicChannels(const ChannelId &ch1, uint8_t sub1, const ChannelId &ch2, uint8_t sub2)
{
    hotCache_.clear();

    QMetaObject::invokeMethod(worker_, "clearAll", Qt::QueuedConnection);

    mosaicTaskEpochIndxsByZoom_.clear();
    mosaicInFlightIndxs_.clear();
    surfaceTaskEpochIndxsByZoom_.clear();
    surfaceManualEpochIndxsByZoom_.clear();

    emit isobathsProcessingCleared();
    emit surfaceProcessingCleared();
    emit mosaicProcessingCleared();

    QMetaObject::invokeMethod(worker_, "setMosaicChannels", Qt::QueuedConnection,
                              Q_ARG(ChannelId, ch1), Q_ARG(uint8_t, sub1),
                              Q_ARG(ChannelId, ch2), Q_ARG(uint8_t, sub2));

    //return;

    for (auto it = epIndxsFromBottomTrack_.cbegin(); it != epIndxsFromBottomTrack_.cend(); ++it) {
        pendingMosaicIndxs_.insert(*it);
    }
    for (auto it = vertIndxsFromBottomTrack_.cbegin(); it != vertIndxsFromBottomTrack_.cend(); ++it) {
        pendingSurfaceIndxs_.insert(qMakePair('0', *it));
    }

    pendingIsobathsWork_ = true;

    scheduleLatest(WorkSet(WF_All), /*replace*/true);
}

void DataProcessor::setMosaicTheme(int indx)
{
    if (mosaicColorTable_.getTheme() == indx) {
        return;
    }

    mosaicColorTable_.setTheme(indx);
    emitMosaicColorTable();
}

void DataProcessor::setMosaicLAngleOffset(float val)
{
    QMetaObject::invokeMethod(worker_, "setMosaicLAngleOffset", Qt::QueuedConnection, Q_ARG(float, val));
}

void DataProcessor::setMosaicRAngleOffset(float val)
{
    QMetaObject::invokeMethod(worker_, "setMosaicRAngleOffset", Qt::QueuedConnection, Q_ARG(float, val));
}

void DataProcessor::setMosaicTileResolution(float val)
{
    return;

    //qDebug() << "DataProcessor::setMosaicTileResolution" << val;
    if (qFuzzyIsNull(val)) {
        return;
    }

    const float convertedResolution = 1.0f / val;
    if (qFuzzyCompare(1.0f + tileResolution_, 1.0f + convertedResolution)) {
        return;
    }

    hotCache_.clear(); // db?

    tileResolution_ = convertedResolution;

    emit isobathsProcessingCleared();
    emit surfaceProcessingCleared();
    emit mosaicProcessingCleared();

    for (auto it = epIndxsFromBottomTrack_.cbegin(); it != epIndxsFromBottomTrack_.cend(); ++it) {
        pendingMosaicIndxs_.insert(*it);
    }
    for (auto it = vertIndxsFromBottomTrack_.cbegin(); it != vertIndxsFromBottomTrack_.cend(); ++it) {
        pendingSurfaceIndxs_.insert(qMakePair('0', *it));
    }

    pendingIsobathsWork_ = true;

    QMetaObject::invokeMethod(worker_, "setMosaicTileResolution", Qt::QueuedConnection, Q_ARG(float, tileResolution_));
    scheduleLatest(WorkSet(WF_All), /*replace*/true);
}

void DataProcessor::setMosaicLevels(float lowLevel, float highLevel)
{
    const auto levels = mosaicColorTable_.getLevels();
    if (qFuzzyCompare(1.0f + levels.first, 1.0f + lowLevel) &&
        qFuzzyCompare(1.0f + levels.second, 1.0f + highLevel)) {
        return;
    }

    mosaicColorTable_.setLevels(lowLevel, highLevel);
    emitMosaicColorTable();
}

void DataProcessor::setMosaicLowLevel(float val)
{
    if (qFuzzyCompare(1.0f + mosaicColorTable_.getLowLevel(), 1.0f + val)) {
        return;
    }

    mosaicColorTable_.setLowLevel(val);
    emitMosaicColorTable();
}

void DataProcessor::setMosaicHighLevel(float val)
{
    if (qFuzzyCompare(1.0f + mosaicColorTable_.getHighLevel(), 1.0f + val)) {
        return;
    }

    mosaicColorTable_.setHighLevel(val);
    emitMosaicColorTable();
}

void DataProcessor::askColorTableForMosaic()
{
    emitMosaicColorTable();
}

void DataProcessor::setMosaicSource(int source)
{
    QMetaObject::invokeMethod(worker_, "setMosaicSource", Qt::QueuedConnection, Q_ARG(int, source));
    restartMosaic();
}

void DataProcessor::setActiveZeroing(bool state)
{
    if (activeZeroing_ == state) {
        return;
    }
    activeZeroing_ = state;

    if (!state) {
        return;
    }
    // Toggling FAKE_COORDS on with a bounded window: pre-toggle paint (possibly real-coords
    // history) would otherwise remain stuck visible on the same zoom. Restart so the next
    // radical recalc replays only the last N onto a clean slate.
    if (mosaicFakeCoordsLastN_ > 0) {
        restartMosaic();
    }
}

void DataProcessor::setMosaicFakeCoordsLastN(int n)
{
    mosaicFakeCoordsLastN_ = std::max(0, n);
}

void DataProcessor::setMosaicFakeCoordsClearOldData(bool state)
{
    mosaicFakeCoordsClearOldData_ = state;
}

void DataProcessor::restartMosaic()
{
    hotCache_.clear();

    QMetaObject::invokeMethod(worker_, "clearMosaic", Qt::QueuedConnection);

    pendingMosaicIndxs_.clear();
    mosaicTaskEpochIndxsByZoom_.clear();
    mosaicInFlightIndxs_.clear();

    emit mosaicProcessingCleared();

    const int mosaicLowAllowed = (activeZeroing_ && mosaicFakeCoordsLastN_ > 0)
        ? std::max(0, mosaicCounter_ - mosaicFakeCoordsLastN_ + 1)
        : 0;
    for (auto it = epIndxsFromBottomTrack_.cbegin(); it != epIndxsFromBottomTrack_.cend(); ++it) {
        if (*it < mosaicLowAllowed) {
            continue;
        }
        pendingMosaicIndxs_.insert(*it);
    }

    scheduleLatest(WorkSet(WF_Mosaic), /*replace*/true);
}

void DataProcessor::emitMosaicColorTable()
{
    const auto table = mosaicColorTable_.getRgbaColors();
    postMosaicColorTable(table);
}

void DataProcessor::onIsobathsUpdated()
{
    if (!updateIsobaths_) {
        return;
    }

    pendingIsobathsWork_ = true;

    scheduleLatest(WorkSet(WF_Isobaths));
}

void DataProcessor::onMosaicUpdated() {
    if (!updateMosaic_ || pendingMosaicIndxs_.isEmpty()) {
        return;
    }

    scheduleLatest(WorkSet(WF_Mosaic));
}

void DataProcessor::onMosaicEpochsProcessed(const QVector<int>& indxs, int zoom)
{
    if (indxs.isEmpty()) {
        return;
    }
    if (zoom <= 0) {
        zoom = zoomFromMpp(tileResolution_);
    }

    auto& processed = mosaicTaskEpochIndxsByZoom_[zoom];
    for (int idx : indxs) {
        processed.insert(idx);
        pendingMosaicIndxs_.remove(idx);
        mosaicInFlightIndxs_.remove(idx);
    }
}

void DataProcessor::runCoalescedWork()
{
    auto idleGuard = qScopeGuard([this] { updateIdle(); });

    if (resetInProgress_.load()) {
        return;
    }

    if (shuttingDown_.load()) {
        return;
    }

    if (jobRunning_.load()) {
        return;
    }

    if (suppressResults_.load()) {
        return;
    }

    if (!isCanStartCalculations()) {
        return;
    }

    const uint32_t maskNow = requestedMask_.exchange(0);
    const bool wantSurface  = maskNow & WF_Surface;
    const bool wantMosaic   = maskNow & WF_Mosaic;
    const bool wantIsobaths = maskNow & WF_Isobaths;

    WorkBundle wb;

    if (wantSurface && updateSurface_) {
        int zoom = lastDataZoomIndx_;
        if (zoom <= 0) {
            zoom = zoomFromMpp(tileResolution_);
        }

        if (!pendingSurfaceIndxs_.isEmpty()) {
            for (auto it = pendingSurfaceIndxs_.cbegin(); it != pendingSurfaceIndxs_.cend(); ++it) {
                if (it->first != '1') {
                    continue;
                }
                for (const auto& z : ZL) {
                    surfaceManualEpochIndxsByZoom_[z.zoom].insert(it->second);
                }
            }
        }

        auto& processed = surfaceTaskEpochIndxsByZoom_[zoom];
        auto& manualPending = surfaceManualEpochIndxsByZoom_[zoom];
        bool cameraPassRequested = surfaceCameraPassPending_;

        if (!pendingSurfaceIndxs_.isEmpty() || !manualPending.isEmpty() || cameraPassRequested) {
            wb.surfaceVec.reserve(pendingSurfaceIndxs_.size() + manualPending.size() + (cameraPassRequested ? 1 : 0));

            if (!manualPending.isEmpty()) {
                for (int idx : std::as_const(manualPending)) {
                    processed.insert(idx);
                    wb.surfaceVec.append(qMakePair('1', idx));
                }
                manualPending.clear();
            }

            if (!pendingSurfaceIndxs_.isEmpty()) {
                for (auto it = pendingSurfaceIndxs_.cbegin(); it != pendingSurfaceIndxs_.cend(); ++it) {
                    if (it->first == '1') {
                        continue;
                    }

                    if (it->first == 'c') {
                        cameraPassRequested = true;
                        continue;
                    }

                    if (it->first == '2') {
                        if (it->second < 0) {
                            continue;
                        }
                        wb.surfaceVec.append(*it);
                        continue;
                    }

                    if (processed.contains(it->second)) {
                        continue;
                    }
                    processed.insert(it->second);
                    wb.surfaceVec.append(*it);
                }

                pendingSurfaceIndxs_.clear();
            }

            if (cameraPassRequested) {
                wb.surfaceVec.append(qMakePair('c', -1));
                surfaceCameraPassPending_ = false;
            }

            if (!wb.surfaceVec.isEmpty()) {
                std::sort(wb.surfaceVec.begin(), wb.surfaceVec.end(), [](const QPair<char,int>& a, const QPair<char,int>& b){ return a.second < b.second; });
            }
        }
    }

    if (wantMosaic && updateMosaic_ && activeZeroing_ && mosaicFakeCoordsLastN_ > 0 && mosaicFakeCoordsClearOldData_) {
        // Radical FAKE_COORDS+N path: every mosaic recalc is a full restart. Wipe caches,
        // queue worker clearMosaic, then schedule a fresh paint of the last N epochs from
        // epIndxsFromBottomTrack_. By design every tick re-renders the tail from scratch.
        hotCache_.clear();
        QMetaObject::invokeMethod(worker_, "clearMosaic", Qt::QueuedConnection);
        mosaicTaskEpochIndxsByZoom_.clear();
        pendingMosaicIndxs_.clear();
        mosaicInFlightIndxs_.clear();

        const int mosaicLowAllowed = std::max(0, mosaicCounter_ - mosaicFakeCoordsLastN_ + 1);
        wb.mosaicVec.reserve(mosaicFakeCoordsLastN_);
        for (int idx : std::as_const(epIndxsFromBottomTrack_)) {
            if (idx >= mosaicLowAllowed && idx <= mosaicCounter_) {
                wb.mosaicVec.append(idx);
            }
        }
        std::sort(wb.mosaicVec.begin(), wb.mosaicVec.end());
        for (int idx : std::as_const(wb.mosaicVec)) {
            mosaicInFlightIndxs_.insert(idx);
        }
        wb.batchMosaicEmit = true;
    }
    else if (wantMosaic && !pendingMosaicIndxs_.isEmpty() && updateMosaic_) {
        int mosaicZoom = lastDataZoomIndx_;
        if (mosaicZoom <= 0) {
            mosaicZoom = zoomFromMpp(tileResolution_);
        }
        auto& processedMosaic = mosaicTaskEpochIndxsByZoom_[mosaicZoom];

        // FAKE_COORDS+N without "Clear old data": still cap work to the last-N window so old
        // backlog doesn't drown the worker. Old paint already on tiles stays as-is.
        const int mosaicLowAllowed = (activeZeroing_ && mosaicFakeCoordsLastN_ > 0)
            ? std::max(0, mosaicCounter_ - mosaicFakeCoordsLastN_ + 1)
            : 0;

        auto it = pendingMosaicIndxs_.begin();
        while (it != pendingMosaicIndxs_.end()) {
            const int idx = *it;
            if (idx < mosaicLowAllowed) {
                it = pendingMosaicIndxs_.erase(it);
                continue;
            }
            if (processedMosaic.contains(idx)) {
                it = pendingMosaicIndxs_.erase(it);
                continue;
            }
            if (mosaicInFlightIndxs_.contains(idx)) {
                ++it;
                continue;
            }
            if (idx <= mosaicCounter_) {
                wb.mosaicVec.append(idx);
                mosaicInFlightIndxs_.insert(idx);
                it = pendingMosaicIndxs_.erase(it);
            }
            else {
                ++it;
            }
        }
        if (!wb.mosaicVec.isEmpty()) {
            std::sort(wb.mosaicVec.begin(), wb.mosaicVec.end());
        }
    }

    if (wantIsobaths && updateIsobaths_ && !updateMosaic_) {
        wb.doIsobaths = pendingIsobathsWork_ || !wb.surfaceVec.isEmpty();
        if (pendingIsobathsWork_) {
            pendingIsobathsWork_ = false;
        }
    }

    if (wb.surfaceVec.isEmpty() && wb.mosaicVec.isEmpty() && !wb.doIsobaths) {
        pendingIsobathsWork_ = false;
        return;
    }

    if (updateMosaic_) {
        wb.doIsobaths = false;
        pendingIsobathsWork_ = false;
    }

    //wb.doIsobaths = false;
    //pendingIsobathsWork_ = false;

    if (!wb.surfaceVec.isEmpty()) {
        // Keep worker-side visible tiles in sync before surface pass starts.
        // Without this ordering, surface job may run with stale/empty visibility
        // until the next camera movement event.
        QMetaObject::invokeMethod(worker_, "setVisibleTileKeys", Qt::BlockingQueuedConnection, Q_ARG(QSet<TileKey>, lastVisTileKeys_));
    }

    nextRunPending_.store(false);
    cancelRequested_.store(false);
    jobRunning_.store(true);

    // queue в воркер в его поток
    QMetaObject::invokeMethod(worker_, "processBundle", Qt::QueuedConnection, Q_ARG(WorkBundle, wb));
}

void DataProcessor::startTimerIfNeeded()
{
    if (defProcType_) {
        auto startOrRestart = [this]() {
            pendingWorkTimer_.stop();
            pendingWorkTimer_.start();
            updateIdle();
        };

        if (QThread::currentThread() == this->thread()) {
            startOrRestart();
        }
        else {
            QMetaObject::invokeMethod(this, startOrRestart, Qt::QueuedConnection);
        }
    }
    else {
        if (QThread::currentThread() == this->thread()) {
            if (!pendingWorkTimer_.isActive()) pendingWorkTimer_.start();
            updateIdle();
        }
        else {
            QMetaObject::invokeMethod(this, [this](){
                if (!pendingWorkTimer_.isActive()) pendingWorkTimer_.start();
                updateIdle();
            }, Qt::QueuedConnection);
        }
    }
}

void DataProcessor::onWorkerFinished()
{
    auto idleGuard = qScopeGuard([this] { updateIdle(); });
    const bool wasCanceled = cancelRequested_.load();

    jobRunning_.store(false);

    if (!mosaicInFlightIndxs_.isEmpty()) {
        if (wasCanceled) {
            for (int idx : std::as_const(mosaicInFlightIndxs_)) {
                pendingMosaicIndxs_.insert(idx);
            }
        }
        mosaicInFlightIndxs_.clear();
    }

    cancelRequested_.store(false);

    if (resetInProgress_.load()) {
        tryFinalizeResetProcessing();
        return;
    }

    if (wasCanceled && updateMosaic_ && !pendingMosaicIndxs_.isEmpty()
            && !suppressResults_.load()) {
        requestedMask_.fetch_or(WF_Mosaic);
        nextRunPending_.store(true);
    }

    if (nextRunPending_.load() && !shuttingDown_.load()) {
        startTimerIfNeeded();
    }
}

void DataProcessor::onDbTilesLoaded(const QList<DbTile> &dbTiles)
{
    if (shuttingDown_.load() || suppressResults_.load()) {
        dbReaderInWork_ = false;
        dbInWorkKeys_.clear();
        notifyPrefetchProgress();
        return;
    }

    dbReaderInWork_ = false;
    const QSet<TileKey> requestedNow = dbInWorkKeys_;
    dbInWorkKeys_.clear();

    TileMap outTiles; // for HotCache
    outTiles.reserve(dbTiles.size());
    QVector<TileKey> loadedKeys;
    loadedKeys.reserve(dbTiles.size());

    for (const DbTile& dt : dbTiles) {
        SurfaceTile tile(dt.key, QVector3D(dt.originX, dt.originY, 0.0f));
        tile.init(dt.tilePx, dt.hmRatio, mppFromZoom(dt.key.zoom));
        if (dt.headIndx != -1 &&!dt.mosaicBlob.isEmpty()) {
            auto bytes = MosaicDB::unpackRaw8(dt.mosaicBlob);
            tile.initImageData(dt.tilePx, dt.hmRatio);
            auto& img = tile.getMosaicImageDataRef();
            if (static_cast<int>(bytes.size()) == int(img.size())) {
                memcpy(img.data(), bytes.data(), size_t(bytes.size()));
            }
        }
        if (dt.hasHeight && !dt.heightBlob.isEmpty()) {
            auto& verts = tile.getHeightVerticesRef();
            MosaicDB::unpackFloat32(dt.heightBlob, verts, dt.hmRatio);
        }
        if (dt.hasMarks && !dt.marksBlob.isEmpty()) {
            auto& marks = tile.getHeightMarkVerticesRef();
            MosaicDB::unpackMarksU8(dt.marksBlob, marks);
        }
        tile.setHeadIndx(dt.headIndx);
        tile.updateHeightIndices();
        tile.setIsUpdated(false);

        outTiles.insert(dt.key, tile);
        loadedKeys.push_back(dt.key);

        nfErase(dt.key);
    }

    if (!outTiles.isEmpty()) {
        hotCache_.putBatch(std::move(outTiles), DataSource::kDataBase);
        notifyPrefetchProgress(); // сообщить префетчерам
    }

    if (!loadedKeys.isEmpty()) {
        QSet<TileKey> addNow;
        for (const auto& k : loadedKeys) {
            if (lastVisTileKeys_.contains(k) && !renderedKeys_.contains(k)) {
                addNow.insert(k);
            }
        }

        if (!addNow.isEmpty()) {
            QSet<TileKey> dummy;
            TileMap delta = hotCache_.getForKeys(addNow, &dummy);
            if (!delta.isEmpty()) {
                emitDelta(std::move(delta), DataSource::kDataBase);
            }
        }
    }

    if (!requestedNow.isEmpty()) {
        QSet<TileKey> loadedSet(loadedKeys.cbegin(), loadedKeys.cend());
        QSet<TileKey> notFoundNow = requestedNow;
        notFoundNow.subtract(loadedSet);
        if (!notFoundNow.isEmpty()) {
            for (const auto& k : notFoundNow) {
                nfTouch(k);
            }
            notifyPrefetchProgress(); // сообщить префетчерам
        }
    }

    if (!dbPendingKeys_.isEmpty()) {
        flushPendingDbKeys();
    }
}

void DataProcessor::postState(DataProcessorType s)
{
    emit sendState(state_ = s);
}

void DataProcessor::postDistCompletedByProcessing(int epIndx, const ChannelId &channelId, float dist)
{
    emit distCompletedByProcessing(epIndx, channelId, dist);
}

void DataProcessor::postDistCompletedByProcessingBatch(const QVector<BottomTrackUpdate>& updates)
{
    if (updates.isEmpty()) {
        return;
    }

    emit distCompletedByProcessingBatch(updates);
}

void DataProcessor::postLastBottomTrackEpochChanged(const ChannelId &channelId, int val, const BottomTrackParam &btP, bool manual, bool redrawAll)
{
    emit lastBottomTrackEpochChanged(channelId, val, btP, manual, redrawAll);
}

void DataProcessor::postMosaicColorTable(const std::vector<uint8_t>& t)
{
    emit sendMosaicColorTable(t);
}

void DataProcessor::postIsobathsLineSegments(const QVector<QVector3D>& lineSegments)
{
    emit sendIsobathsLineSegments(lineSegments);
}

void DataProcessor::requestPipelineStats()
{
    if (!worker_) {
        return;
    }

    QMetaObject::invokeMethod(worker_, "reportPipelineStats", Qt::QueuedConnection);
}

void DataProcessor::postPipelineStats(const QVariantMap& stats)
{
    QVariantMap out = stats;

    out["state"]             = static_cast<int>(state_);
    out["updateSurface"]     = updateSurface_;
    out["updateIsobaths"]    = updateIsobaths_;
    out["updateBottomTrack"] = updateBottomTrack_;
    out["updateMosaic"]      = updateMosaic_;
    out["openingFile"]       = isOpeningFile_;
    out["bottomTrackBusy"]   = btBusy_;
    out["dbReady"]           = isDbReady();
    out["lastEpochIndx"]     = static_cast<qulonglong>(epochCounter_);
    out["lastChartIndx"]     = static_cast<qulonglong>(chartsCounter_);
    out["queuedSurface"]     = pendingSurfaceIndxs_.size();
    out["queuedBtVertices"]  = epIndxsFromBottomTrack_.size();

    emit pipelineStats(out);
}

void DataProcessor::requestSurfaceExportSnapshot(int requestId, quint64 knownRevision)
{
    ComputeWorker* worker = worker_;
    const bool posted = worker && !shuttingDown_.load()
                        && QMetaObject::invokeMethod(worker, [worker, requestId, knownRevision]() {
                               worker->makeSurfaceExportSnapshot(requestId, knownRevision);
                           }, Qt::QueuedConnection);
    if (!posted) {
        emit surfaceExportSnapshotReady(requestId, nullptr);
    }
}

void DataProcessor::postSurfaceExportSnapshot(int requestId, SurfaceExportSnapshotPtr snapshot)
{
    emit surfaceExportSnapshotReady(requestId, snapshot);
}

void DataProcessor::requestMosaicStats(int probeWindow)
{
    if (!worker_) {
        return;
    }

    QMetaObject::invokeMethod(worker_, "reportMosaicStats", Qt::QueuedConnection, Q_ARG(int, probeWindow));
}

void DataProcessor::postMosaicStats(const QVariantMap& stats)
{
    QVariantMap out = stats;

    out["state"]            = static_cast<int>(state_);
    out["updateMosaic"]     = updateMosaic_;
    out["updateBottomTrack"]= updateBottomTrack_;
    out["openingFile"]      = isOpeningFile_;
    out["dbReady"]          = isDbReady();
    out["zeroing"]          = activeZeroing_;
    out["fakeCoordsLastN"]  = mosaicFakeCoordsLastN_;
    out["lastMosaicIndx"]   = mosaicCounter_;
    out["queuedMosaic"]     = pendingMosaicIndxs_.size();

    emit mosaicStats(out);
}

void DataProcessor::onBottomTrackStarted()
{
    btBusy_ = true;
    updateIdle();
}

void DataProcessor::onBottomTrackFinished()
{
    auto idleGuard = qScopeGuard([this] { updateIdle(); });
    btBusy_ = false;

    if (resetInProgress_.load()) {
        tryFinalizeResetProcessing();
        return;
    }

    tryScheduleAutoBottomTrack(epochCounter_);

    if (!forceVisibleRefreshAfterBottomTrack_) {
        return;
    }
    forceVisibleRefreshAfterBottomTrack_ = false;

    QTimer::singleShot(0, this, [this]() {
        if (shuttingDown_.load()) {
            return;
        }
        if (!updateSurface_ && !updateMosaic_) {
            return;
        }

        if (updateSurface_) {
            // After manual/redrawAll bottom-track runs, force one visible camera pass
            // so updated triangulation is rasterized without requiring camera movement.
            surfaceCameraPassPending_ = true;
        }

        onCameraMoved();
        if (updateMosaic_) {
            pumpVisible();
        }
    });
}

void DataProcessor::onSendSavedKeys(QVector<TileKey> savedKeys)
{
    hotCache_.onSendSavedTiles(savedKeys);
}

void DataProcessor::requestTilesFromDB(const QSet<TileKey>& keys)
{
    if (shuttingDown_.load() || suppressResults_.load() || !dbReader_ || keys.isEmpty()) {
        return;
    }
    // FAKE_COORDS + bounded window: DB holds pre-erase paint that doesn't match the rolling
    // window state. Showing it would leak "old garbage" into the renderer.
    if (activeZeroing_ && mosaicFakeCoordsLastN_ > 0) {
        return;
    }

    dbPendingKeys_.unite(keys);

    flushPendingDbKeys();
}

quint64 DataProcessor::prefetchProgressTick() const
{
    return prefetchTick_.load(std::memory_order_relaxed);
}

void DataProcessor::prefetchWait(quint64 lastTick)
{
    QMutexLocker lk(&prefetchMu_);

    // ждём пока тик изменится (или разбудят)
    while (prefetchTick_.load(std::memory_order_relaxed) == lastTick) {
        if (shuttingDown_.load() || isCancelRequested()) {
            break;
        }
        prefetchCv_.wait(&prefetchMu_, 200);
    }
}

void DataProcessor::flushPendingDbKeys()
{
    if (shuttingDown_.load() || suppressResults_.load() || !dbReader_ || dbPendingKeys_.isEmpty() || dbReaderInWork_) {
        return;
    }

    QSet<TileKey> dbReq;
    dbReq.reserve(dbPendingKeys_.size());

    for (auto it = dbPendingKeys_.begin(); it != dbPendingKeys_.end(); ) {
        const auto& k = *it;
        if (!dbInWorkKeys_.contains(k)) {
            dbReq.insert(k);
            dbInWorkKeys_.insert(k);
            it = dbPendingKeys_.erase(it);
        }
        else {
            ++it;
        }
    }

    if (dbReq.isEmpty()) {
        return;
    }

    if (dbIsReady_.load(std::memory_order_relaxed)) {
        dbReaderInWork_ = true;
        emit dbLoadTilesForKeys(dbReq);
    }
}

void DataProcessor::postIsobathsLabels(const QVector<IsobathUtils::LabelParameters>& labels)
{
    emit sendIsobathsLabels(labels);
}

void DataProcessor::postSurfaceTiles(TileMap tiles, bool isMosaic)
{
    if (tiles.isEmpty()) {
        return;
    }
    if (suppressResults_.load()) {
        notifyPrefetchProgress();
        return;
    }

    for (auto it = tiles.cbegin(); it != tiles.cend(); ++it) { // удалить из не найдено
        nfErase(it.key());
    }

    bool canSendToRender = false;
    if (isMosaic) {
        canSendToRender = updateMosaic_;
    } else {
        canSendToRender = updateSurface_;
    }

    if (canSendToRender) { // в рендер — только видимые
        TileMap prepaired;
        for (auto it = tiles.cbegin(); it != tiles.cend(); ++it) {
            const auto& k = it.key();
            if (lastVisTileKeys_.contains(k)) {
                prepaired.insert(k, it.value());
            }
        }

        if (!prepaired.isEmpty()) {
            emitDelta(std::move(prepaired), DataSource::kCalculation);
        }
    }

    hotCache_.putBatch(std::move(tiles), DataSource::kCalculation);
    notifyPrefetchProgress(); // сообщить префетчерам
}

void DataProcessor::postMinZ(float val)
{
    QMetaObject::invokeMethod(worker_, "setMinZ", Qt::QueuedConnection, Q_ARG(float, val));

    emit sendSurfaceMinZ(val); // to surface view

    if (!updateMosaic_) {
        pendingIsobathsWork_ = true;
        scheduleLatest(WorkSet(WF_Isobaths));
    }
}

void DataProcessor::postMaxZ(float val)
{
    QMetaObject::invokeMethod(worker_, "setMaxZ", Qt::QueuedConnection, Q_ARG(float, val));

    emit sendSurfaceMaxZ(val); // to surface view

    if (!updateMosaic_) {
        pendingIsobathsWork_ = true;
        scheduleLatest(WorkSet(WF_Isobaths));
    }
}

void DataProcessor::postSurfaceColorTable(const std::vector<uint8_t> &t)
{
    lastSurfaceColorTable_ = t;
    emit sendSurfaceTextureTask(t);
}

void DataProcessor::postSurfaceColorIntervalsSize(int size)
{
    lastSurfaceColorIntervalsSize_ = size;
    emit sendSurfaceColorIntervalsSize(size);
}

void DataProcessor::postSurfaceStepSize(float lineStepSize)
{
    lastSurfaceStepSize_ = lineStepSize;
    emit sendSurfaceStepSize(lineStepSize);
}

void DataProcessor::resendSurfaceColorTable()
{
    if (!lastSurfaceColorTable_.empty()) {
        emit sendSurfaceTextureTask(lastSurfaceColorTable_);
    }
    if (lastSurfaceColorIntervalsSize_ > 0) {
        emit sendSurfaceColorIntervalsSize(lastSurfaceColorIntervalsSize_);
    }
    if (lastSurfaceStepSize_ > 0.0f) {
        emit sendSurfaceStepSize(lastSurfaceStepSize_);
    }
}

void DataProcessor::changeState(const DataProcessorType& state)
{
    emit sendState(state_ = state);
}

void DataProcessor::clearBottomTrackProcessing()
{
    bottomTrackWindowCounter_ = 0;
    btBusy_ = false;
    forceVisibleRefreshAfterBottomTrack_ = false;
    updateIdle();

    QMetaObject::invokeMethod(btWorker_, "clearBottomTrack", Qt::QueuedConnection);
}

void DataProcessor::clearIsobathsProcessing()
{
    pendingIsobathsWork_ = false;

    QMetaObject::invokeMethod(worker_, "clearIsobaths", Qt::QueuedConnection);
}

void DataProcessor::clearMosaicProcessing()
{
    pendingMosaicIndxs_.clear();
    mosaicTaskEpochIndxsByZoom_.clear();
    mosaicInFlightIndxs_.clear();

    QMetaObject::invokeMethod(worker_, "clearMosaic", Qt::QueuedConnection);
}

void DataProcessor::clearSurfaceProcessing()
{
    pendingSurfaceIndxs_.clear();
    surfaceCameraPassPending_ = false;
    surfaceTaskEpochIndxsByZoom_.clear();
    surfaceManualEpochIndxsByZoom_.clear();
    surfaceEdgeLimitUpdatedZooms_.clear();

    QMetaObject::invokeMethod(worker_, "clearSurface", Qt::QueuedConnection);
}

void DataProcessor::clearAllProcessings()
{
    auto idleGuard = qScopeGuard([this] { updateIdle(); });
    closeDB();
    pendingWorkTimer_.stop();
    cameraRectCoalesceTimer_.stop();
    pendingIsobathsWork_ = false;
    pendingMosaicIndxs_.clear();
    mosaicTaskEpochIndxsByZoom_.clear();
    mosaicInFlightIndxs_.clear();
    pendingSurfaceIndxs_.clear();
    surfaceCameraPassPending_ = false;
    surfaceTaskEpochIndxsByZoom_.clear();
    surfaceManualEpochIndxsByZoom_.clear();
    surfaceEdgeLimitDirty_ = false;
    surfaceEdgeLimitUpdatedZooms_.clear();
    epIndxsFromBottomTrack_.clear();
    vertIndxsFromBottomTrack_.clear();
    epochToBottomTrackVertIndx_.clear();
    bottomTrackWindowCounter_ = 0;
    btBusy_ = false;
    forceVisibleRefreshAfterBottomTrack_ = false;

    QMetaObject::invokeMethod(worker_, "clearAll", Qt::QueuedConnection);

    state_ = DataProcessorType::kUndefined;

    chartsCounter_ = 0;
    bottomTrackCounter_ = 0;
    epochCounter_ = 0;
    positionCounter_ = 0;
    attitudeCounter_ = 0;
    mosaicCounter_ = 0;
    cancelRequested_ = false;
    jobRunning_ = false;
    nextRunPending_ = false;
    requestedMask_ = 0;
    hotCache_.clear();
    dbReaderInWork_ = false;
    lastViewRect_ = QRectF();
    pendingCameraRect_ = QRectF();
    cameraRectPending_ = false;
    cameraRectProcessing_ = false;
    lastVisTileKeys_.clear();
    lastVisTilesZoom_ = 0;
    //lastDataZoomIndx_ = 0;
    dbPendingKeys_.clear();
    dbInWorkKeys_.clear();
    renderedKeys_.clear();

    dbNotFoundIndxs_.clear();
    dbNotFoundOrder_.clear();
    dbNotFoundPos_.clear();

    emit isobathsProcessingCleared();
    emit surfaceProcessingCleared();
    emit mosaicProcessingCleared();
}

void DataProcessor::scheduleLatest(WorkSet mask, bool replace, bool clearUnrequestedPending) noexcept
{
    if (shuttingDown_.load()) {
        return;
    }
    if (resetInProgress_.load()) {
        return;
    }

    const uint32_t m = toMask(mask);
    if (defProcType_) { // interrupt previous task
        if (jobRunning_.load()) {
            cancelRequested_.store(true);
            if (m & WF_Mosaic) {
                for (int idx : std::as_const(mosaicInFlightIndxs_)) {
                    pendingMosaicIndxs_.insert(idx);
                }
                mosaicInFlightIndxs_.clear();
            }
        }
    }
    if (replace) {
        requestedMask_.store(m);
    }
    else {
        requestedMask_.fetch_or(m);
    }

    if (clearUnrequestedPending) {
        if (!(m & WF_Surface)) {
            pendingSurfaceIndxs_.clear();
        }
        if (!(m & WF_Mosaic)) {
            pendingMosaicIndxs_.clear();
        }
        if (!(m & WF_Isobaths)) {
            pendingIsobathsWork_ = false;
        }
    }

    nextRunPending_.store(true);

    if (replace && jobRunning_.load()) {
        cancelRequested_.store(true);
    }

    startTimerIfNeeded();
}

void DataProcessor::openDB()
{
    if (shuttingDown_.load() || dbReader_ || dbWriter_) {
        return;
    }

    if (const QString dbPath = MosaicDB::surfaceDbPath(); !MosaicDB::removeDbFiles(dbPath)) {
        qWarning() << "Failed to cleanup previous mosaic cache" << dbPath;
    }

    // writer
    dbWriter_ = new MosaicDB(DbRole::Writer, true /*delete temp db files*/);
    MosaicDB* const writer = dbWriter_;
    writer->moveToThread(&dbWriteThread_);

    QMetaObject::invokeMethod(writer, [writer]() {
        if (!writer->open()) {
            qWarning() << "DB Writer open failed";
        }
    }, Qt::QueuedConnection);

    // схема готова - запускаем reader
    connect(writer, &MosaicDB::schemaReady, this, [this, writer]() {
        if (writer != dbWriter_ || shuttingDown_.load()) {
            return;
        }

        dbIsReady_.store(true, std::memory_order_relaxed);

        // reader
        dbReader_ = new MosaicDB(DbRole::Reader);
        MosaicDB* const reader = dbReader_;
        reader->moveToThread(&dbReadThread_);
        QMetaObject::invokeMethod(reader, [reader]() {
            if (!reader->open()) {
                qWarning() << "DB Reader open failed";
            }
        }, Qt::QueuedConnection);

        // reader conns
        connect(this,   &DataProcessor::dbLoadTilesForKeys,    reader, &MosaicDB::loadTilesForKeys,        Qt::QueuedConnection);
        connect(reader, &MosaicDB::tilesLoadedForKeys,         this,   &DataProcessor::onDbTilesLoaded,    Qt::QueuedConnection);
        connect(this,   &DataProcessor::dbCheckAnyTileForZoom, reader, &MosaicDB::checkAnyTileForZoom,     Qt::QueuedConnection);
        connect(reader, &MosaicDB::anyTileForZoom,             this,   &DataProcessor::onDbAnyTileForZoom, Qt::QueuedConnection);

        dbReadThread_.setObjectName("MosaicDBReaderThread");
        dbReadThread_.start();

        flushPendingDbKeys(); // были запросы
    }, Qt::QueuedConnection);

    // writer conns
    connect(this,   &DataProcessor::dbSaveTiles,  writer, &MosaicDB::saveTiles,        Qt::QueuedConnection);
    connect(writer, &MosaicDB::sendSavedKeys,     this,   &DataProcessor::onSendSavedKeys, Qt::QueuedConnection);

    dbWriteThread_.setObjectName("MosaicDBWriterThread");
    dbWriteThread_.start();
}

void DataProcessor::closeDB()
{
    dbReadThread_.requestInterruption();
    dbWriteThread_.requestInterruption();

    auto finalizeAndDelete = [](MosaicDB* db, QThread& thread) {
        if (!db) {
            return;
        }

        if (db->thread() == QThread::currentThread()) {
            db->finalizeAndClose();
            delete db;
            return;
        }

        if (thread.isRunning()) {
            QMetaObject::invokeMethod(db, [db]() {
                db->finalizeAndClose();
                delete db;
            }, Qt::BlockingQueuedConnection);
            return;
        }

        db->finalizeAndClose();
        delete db;
    };

    MosaicDB* const reader = dbReader_;
    dbReader_ = nullptr;
    finalizeAndDelete(reader, dbReadThread_);
    if (dbReadThread_.isRunning()) {
        dbReadThread_.quit();
        dbReadThread_.wait();
    }

    MosaicDB* const writer = dbWriter_;
    dbWriter_ = nullptr;
    finalizeAndDelete(writer, dbWriteThread_);
    if (dbWriteThread_.isRunning()) {
        dbWriteThread_.quit();
        dbWriteThread_.wait();
    }

    dbIsReady_.store(false, std::memory_order_relaxed);
    notifyPrefetchProgress(); // сообщить префетчерам

    if (const QString dbPath = MosaicDB::surfaceDbPath(); !MosaicDB::removeDbFiles(dbPath)) {
        qWarning() << "Failed to remove mosaic cache" << dbPath;
    }

    //qDebug() << "DB closed";
}

void DataProcessor::emitDelta(TileMap &&upserts, DataSource src)
{
    if (upserts.isEmpty()) {
        return;
    }

    markTilesBySource(upserts, src);

    // в рендер: сам удалит всё, чего нет
    emit sendSurfaceTilesIncremental(upserts, lastVisTileKeys_);

    // «что отрисовано»
    renderedKeys_.intersect(lastVisTileKeys_); // выкидываем то, что больше не видно (проверить)
    for (auto it = upserts.cbegin(); it != upserts.cend(); ++it) {
        renderedKeys_.insert(it.key());
    }
}

void DataProcessor::pumpVisible()
{
    QSet<TileKey> needAdd = lastVisTileKeys_;

    // check RENDER, PENDING DB/PROC
    needAdd.subtract(renderedKeys_);
    needAdd.subtract(dbPendingKeys_);
    if (needAdd.empty()) {
        //qDebug() << "needAdd.empty() - return";
        return;
    }

    // CHECK IN HOT CACHE
    QSet<TileKey> missFromHotCache;
    TileMap fromHotCache = hotCache_.getForKeys(needAdd, &missFromHotCache);

    if (!fromHotCache.isEmpty()) {
        emitDelta(std::move(fromHotCache), DataSource::kHotCache);
    }
    if (missFromHotCache.isEmpty()) {
        return;
    }

    missFromHotCache.subtract(dbNotFoundIndxs_); // убрать те, которых нет в бд

    if (missFromHotCache.isEmpty()) {
        return;
    }

    requestTilesFromDB(missFromHotCache);
}

bool DataProcessor::isValidZoomIndx(int zoomIndx) const
{
    return zoomIndx >= mosaicIndexProvider_.getMaxZoom() && zoomIndx <= mosaicIndexProvider_.getMinZoom();
}

void DataProcessor::handleSurfaceZoomChangeIfReady(int zoom, const QSet<TileKey>& keys)
{
    if (!surfaceZoomChangedPending_) {
        return;
    }

    if (!updateSurface_) {
        surfaceZoomChangedPending_ = false;
        return;
    }

    if (keys.isEmpty()) {
        return;
    }

    for (const TileKey& k : keys) {
        if (k.zoom != zoom) {
            return;
        }
    }

    QSet<TileKey> missing;
    TileMap cached = hotCache_.getForKeys(keys, &missing);

    const bool fullCoverage = missing.isEmpty() && !cached.isEmpty();
    QMetaObject::invokeMethod(worker_, "applySurfaceZoomChange", Qt::QueuedConnection,
                              Q_ARG(TileMap, cached),
                              Q_ARG(bool, fullCoverage));

    if (surfaceEdgeLimitDirty_ && !surfaceEdgeLimitUpdatedZooms_.contains(zoom)) {
        surfaceEdgeLimitUpdatedZooms_.insert(zoom);
        if (fullCoverage) {
            QMetaObject::invokeMethod(worker_, "reapplySurfaceEdgeLimit", Qt::QueuedConnection);
        }
    }

    if (updateIsobaths_ && !updateMosaic_) {
        pendingIsobathsWork_ = true;
        scheduleLatest(WorkSet(WF_Isobaths));
    }

    surfaceZoomChangedPending_ = false;
}

void DataProcessor::nfTouch(const TileKey &k)
{
    auto it = dbNotFoundPos_.find(k);
    if (it != dbNotFoundPos_.end()) {
        dbNotFoundOrder_.splice(dbNotFoundOrder_.end(), dbNotFoundOrder_, it.value()); // в хвост
        return;
    }

    dbNotFoundOrder_.push_back(k); // новый
    auto newIt = dbNotFoundOrder_.end();
    --newIt; // только что добавленный
    dbNotFoundPos_.insert(k, newIt);
    dbNotFoundIndxs_.insert(k);

    if (static_cast<int>(dbNotFoundOrder_.size()) > dbNotFoundLimit_) { // переполнение
        const TileKey& old = dbNotFoundOrder_.front();
        dbNotFoundPos_.remove(old);
        dbNotFoundIndxs_.remove(old);
        dbNotFoundOrder_.pop_front();
    }
}

void DataProcessor::nfErase(const TileKey &k)
{
    auto it = dbNotFoundPos_.find(k);
    if (it == dbNotFoundPos_.end()) {
        return;
    }

    dbNotFoundOrder_.erase(it.value());
    dbNotFoundPos_.erase(it);
    dbNotFoundIndxs_.remove(k);
}

bool DataProcessor::isCanStartCalculations() const
{
    return chartsCounter_ || bottomTrackCounter_ || epochCounter_ || positionCounter_ || attitudeCounter_ || mosaicCounter_;
}

void DataProcessor::requestCancel() noexcept
{
    nextRunPending_.store(true);
    cancelRequested_.store(true);
    notifyPrefetchProgress(); // сообщить префетчерам
}

void DataProcessor::onUpdateDataZoom(int zoom) // calc or db
{

    if (!isValidZoomIndx(zoom)) {
        return;
    }

    if (zoom == lastDataZoomIndx_) {
        //qDebug() << "Skip: zoom already applied" << zoom;
        return;
    }

    //
    pendingIsobathsWork_ = false;
    pendingMosaicIndxs_.clear();
    mosaicInFlightIndxs_.clear();
    pendingSurfaceIndxs_.clear();

    lastDataZoomIndx_ = zoom;

    const float pxPerMeter = ZL[zoom - 1].pxPerMeter;
    if (!std::isfinite(pxPerMeter)) {
        return;
    }
    //qDebug() << "pxPerMeter" << pxPerMeter;

    tileResolution_ = 1.0f / pxPerMeter;
    QMetaObject::invokeMethod(worker_, "setMosaicTileResolution", Qt::QueuedConnection, Q_ARG(float, tileResolution_));

    surfaceZoomChangedPending_ = updateSurface_;
    surfaceCameraPassPending_ = updateSurface_;
    handleSurfaceZoomChangeIfReady(lastDataZoomIndx_, lastVisTileKeys_);

    if (!updateMosaic_) {
        return;
    }

    emit mosaicProcessingCleared();
    emit surfaceProcessingCleared();

    // FAKE_COORDS + bounded last-N: wipe mosaic state on zoom change and replay only the last N
    // epochs. Without this the new zoom would either lazy-erase huge backlogs as soon as the
    // first new epoch arrives, or inherit stale paint from a prior visit.
    if (activeZeroing_ && mosaicFakeCoordsLastN_ > 0) {
        restartMosaic();
        return;
    }

    if (hotCache_.checkAnyTileForZoom(lastDataZoomIndx_)) {
        pumpVisible();
    }
    else {
        if (dbIsReady_) {
            emit dbCheckAnyTileForZoom(lastDataZoomIndx_);
        }
    }
}

void DataProcessor::setFilePath(QString filePath)
{
    Q_UNUSED(filePath);
}

void DataProcessor::onSendDataRectRequest(float minX, float minY, float maxX, float maxY)
{
    if (resetInProgress_.load()) {
        return;
    }

    if (!cameraRectProcessing_) {
        pendingCameraRect_ = QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
        cameraRectPending_ = true;
        if (!cameraRectCoalesceTimer_.isActive()) {
            cameraRectCoalesceTimer_.start();
        }
        return;
    }

    int reqZoom = lastDataZoomIndx_;
    if (!isValidZoomIndx(reqZoom)) {
        reqZoom = zoomFromMpp(tileResolution_);
    }
    if (!isValidZoomIndx(reqZoom)) {
        const int minZoom = mosaicIndexProvider_.getMaxZoom();
        const int maxZoom = mosaicIndexProvider_.getMinZoom();
        if (minZoom <= maxZoom) {
            if (reqZoom <= 0) {
                reqZoom = minZoom;
            }
            reqZoom = std::clamp(reqZoom, minZoom, maxZoom);
        }
    }
    if (!isValidZoomIndx(reqZoom)) {
        return;
    }

    if (!isValidZoomIndx(lastDataZoomIndx_)) {
        lastDataZoomIndx_ = reqZoom;
        const float mpp = mppFromZoom(reqZoom);
        if (std::isfinite(mpp) && mpp > 0.0f) {
            tileResolution_ = mpp;
            QMetaObject::invokeMethod(worker_, "setMosaicTileResolution", Qt::QueuedConnection, Q_ARG(float, tileResolution_));
        }
    }

    // rect
    const QRectF viewRect(QPointF(minX, minY), QPointF(maxX, maxY));
    if (viewRect == lastViewRect_) {
        return;
    }

    // tiles
    //const auto tiles = mosaicIndexProvider_.tilesInRectNed(viewRect, zoomIndx, /*padTiles*/1); // been
    std::array<QPointF, 4> visQuad = { viewRect.topLeft(), viewRect.topRight(), viewRect.bottomRight(), viewRect.bottomLeft() };
    const auto tiles = mosaicIndexProvider_.tilesInQuadNed(visQuad, reqZoom, 1); // new
    if (tiles == lastVisTileKeys_) {
        lastViewRect_ = viewRect;
        return;
    }

    QSet<TileKey> addedTiles;
    if (lastVisTilesZoom_ == reqZoom) {
        addedTiles = tiles;
        addedTiles.subtract(lastVisTileKeys_);
    }

    QSet<TileKey> reopenTiles = addedTiles;
    if (!addedTiles.isEmpty()) {
        for (const TileKey& key : std::as_const(addedTiles)) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const TileKey neighbor(key.x + dx, key.y + dy, key.zoom);
                    if (tiles.contains(neighbor)) {
                        reopenTiles.insert(neighbor);
                    }
                }
            }
        }
    }

    QMetaObject::invokeMethod(worker_, "setVisibleTileKeys", Qt::QueuedConnection, Q_ARG(QSet<TileKey>, tiles));

    // store new request
    lastViewRect_ = viewRect;
    lastVisTileKeys_ = tiles;
    lastVisTilesZoom_ = reqZoom;

    if (updateSurface_ && !reopenTiles.isEmpty()) {
        int zoom = reqZoom;
        if (zoom <= 0) {
            zoom = zoomFromMpp(tileResolution_);
        }
        if (zoom > 0) {
            auto& processedSurface = surfaceTaskEpochIndxsByZoom_[zoom];
            const QSet<int> addedSurfaceEpochs = collectSurfaceEpochsForTilesSet(zoom, reopenTiles);
            for (int idx : std::as_const(addedSurfaceEpochs)) {
                processedSurface.remove(idx);
            }
        }
        // When view enters previously unseen tiles, some crossing triangles may not be reseeded
        // by visible-vertex logic alone. Request a one-shot camera pass to fill these gaps.
        surfaceCameraPassPending_ = true;
    }

    handleSurfaceZoomChangeIfReady(reqZoom, tiles);

    if (!updateSurface_ && !updateMosaic_) {
        return;
    }

    pumpVisible();

    onCameraMoved();
}

void DataProcessor::tryCalcTiles()
{
    //qDebug() << "DataProcessor::tryCalcTiles";

    if (shuttingDown_.load()) {
        return;
    }

    emit isobathsProcessingCleared();
    emit surfaceProcessingCleared();
    emit mosaicProcessingCleared();

    // замена на то что пришло с камеры?
    for (auto it = epIndxsFromBottomTrack_.cbegin(); it != epIndxsFromBottomTrack_.cend(); ++it) {
        pendingMosaicIndxs_.insert(*it);
    }
    enqueueSurfaceMissingForZoom(lastDataZoomIndx_);
    pendingIsobathsWork_ = true;

    QMetaObject::invokeMethod(worker_, "setMosaicTileResolution", Qt::QueuedConnection, Q_ARG(float, tileResolution_));
    scheduleLatest(WorkSet(WF_All), /*replace*/true);
}

TileMap DataProcessor::fetchFromHotCache(const QSet<TileKey> &keys, QSet<TileKey> *missing)
{
    auto retVal = hotCache_.getForKeys(keys, missing);

    //if (!missing->empty())
    //{
    //    qDebug() << "perhaps marginTiles" << missing->size();
    //}

    return retVal;
}

void DataProcessor::filterNotFoundOut(const QSet<TileKey> &in, QSet<TileKey> *out)
{
    if (!out) {
        return;
    }

    QSet<TileKey> res = in;
    res.subtract(dbNotFoundIndxs_);

    *out = std::move(res);
}

void DataProcessor::shutdown()
{
    //qDebug() << "DataProcessor::shutdown()";

    if (shuttingDown_.exchange(true)) {
        return;
    }

    pendingWorkTimer_.stop();
    notifyPrefetchProgress();

    updateBottomTrackFromScene3d_ = false;
    updateBottomTrackFromSettings_ = false;
    updateBottomTrack_ = false;
    updateSurface_ = false;
    updateIsobaths_ = false;
    updateMosaic_ = false;
    updateDatasetSpatialIndexingState();

    pendingSurfaceIndxs_.clear();
    pendingMosaicIndxs_.clear();
    pendingIsobathsWork_ = false;
    requestedMask_.store(0);
    nextRunPending_.store(false);

    requestCancel();
    computeThread_.requestInterruption();
    btThread_.requestInterruption();
    dbReadThread_.requestInterruption();
    dbWriteThread_.requestInterruption();

    auto waitForThread = [](QThread& thread, int timeoutMs) -> bool {
        if (!thread.isRunning()) {
            return true;
        }

        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&thread, &QThread::finished, &loop, &QEventLoop::quit);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(timeoutMs);
        if (!thread.isRunning()) {
            return true;
        }
        loop.exec();
        return !thread.isRunning();
    };

    computeThread_.quit();
    if (!waitForThread(computeThread_, 3000)) {
        qWarning() << "ComputeWorkerThread did not stop in time; retrying graceful wait";
        computeThread_.requestInterruption();
        computeThread_.quit();
        waitForThread(computeThread_, 7000);
    }

    btThread_.quit();
    if (!waitForThread(btThread_, 3000)) {
        qWarning() << "BtWorkerThread did not stop in time; retrying graceful wait";
        btThread_.requestInterruption();
        btThread_.quit();
        waitForThread(btThread_, 7000);
    }

    if (dbReader_) {
        if (dbReadThread_.isRunning()) {
            QMetaObject::invokeMethod(dbReader_, "finalizeAndClose", Qt::BlockingQueuedConnection);
        } else {
            dbReader_->finalizeAndClose();
        }
        dbReadThread_.quit();
        if (!waitForThread(dbReadThread_, 2000)) {
            qWarning() << "MosaicDBReaderThread did not stop in time; waiting until it exits";
            dbReadThread_.wait();
        }
        delete dbReader_;
        dbReader_ = nullptr;
    }

    if (dbWriter_) {
        if (dbWriteThread_.isRunning()) {
            QMetaObject::invokeMethod(dbWriter_, "finalizeAndClose", Qt::BlockingQueuedConnection);
        } else {
            dbWriter_->finalizeAndClose();
        }
        dbWriteThread_.quit();
        if (!waitForThread(dbWriteThread_, 2000)) {
            qWarning() << "MosaicDBWriterThread did not stop in time; waiting until it exits";
            dbWriteThread_.wait();
        }
        delete dbWriter_;
        dbWriter_ = nullptr;
    }

    if (worker_) {
        delete worker_;
        worker_ = nullptr;
    }

    dbIsReady_ = false;

    //qDebug() << "DataProcessor::shutdown()";
}

void DataProcessor::onSendTilesByZoom(int epochIndx, const QMap<int, QSet<TileKey> > &tilesByZoom)
{
    //qDebug() << "DataProcessor::onSendDimRects" << epochIndx;

    const bool skipSchedulingForDisabledLayers = datasetState_ != 2 && !updateMosaic_ && !updateSurface_;

    const int minZoom = 7;
    if (tileEpochIndxsByZoom_.size() < minZoom) {
        tileEpochIndxsByZoom_.resize(minZoom);
    }

    for (auto it = tilesByZoom.cbegin(); it != tilesByZoom.cend(); ++it) {
        const int zoom = it.key() - 1;
        if (zoom < 0 || zoom >= tileEpochIndxsByZoom_.size()) {
            continue;
        }

        auto& indexForZoom = tileEpochIndxsByZoom_[zoom];
        const QSet<TileKey>& tileSet = it.value();
        for (const TileKey& tk : tileSet) {
            auto& epochList = indexForZoom[tk];
            if (epochList.isEmpty() || epochList.back() != epochIndx) {
                epochList.push_back(epochIndx);
            }
        }
    }

    if (skipSchedulingForDisabledLayers) {
        return;
    }

    if (lastVisTileKeys_.isEmpty()) {
        return;
    }

    int zoom = lastDataZoomIndx_;
    if (zoom <= 0) {
        zoom = zoomFromMpp(tileResolution_);
    }
    if (zoom <= 0) {
        return;
    }

    const auto zoomTilesIt = tilesByZoom.constFind(zoom);
    if (zoomTilesIt == tilesByZoom.cend() || zoomTilesIt->isEmpty()) {
        return;
    }

    bool intersectsVisible = false;
    for (const TileKey& key : zoomTilesIt.value()) {
        if (lastVisTileKeys_.contains(key)) {
            intersectsVisible = true;
            break;
        }
    }
    if (!intersectsVisible) {
        return;
    }

    bool addedMosaic = false;
    bool addedSurface = false;

    if (updateMosaic_) {
        auto& processed = mosaicTaskEpochIndxsByZoom_[zoom];
        if (!processed.contains(epochIndx) &&
            !pendingMosaicIndxs_.contains(epochIndx) &&
            !mosaicInFlightIndxs_.contains(epochIndx)) {
            pendingMosaicIndxs_.insert(epochIndx);
            addedMosaic = true;
        }
    }

    if (updateSurface_) {
        auto& processedSurface = surfaceTaskEpochIndxsByZoom_[zoom];
        const auto& manualPending = surfaceManualEpochIndxsByZoom_[zoom];
        auto tryAddSurfaceByEpoch = [&](int epIdx) {
            const auto vertIt = epochToBottomTrackVertIndx_.constFind(epIdx);
            if (vertIt == epochToBottomTrackVertIndx_.cend()) {
                return;
            }
            const int vertIdx = vertIt.value();
            if (!vertIndxsFromBottomTrack_.contains(vertIdx)) {
                return;
            }
            if (processedSurface.contains(vertIdx) || manualPending.contains(vertIdx)) {
                return;
            }
            const QPair<char, int> pair('0', vertIdx);
            if (pendingSurfaceIndxs_.contains(pair)) {
                return;
            }
            pendingSurfaceIndxs_.insert(pair);
            addedSurface = true;
        };

        // epoch coverage is segment-based (epoch i -> i+1), surface is vertex-based.
        // Add both endpoints of the segment.
        tryAddSurfaceByEpoch(epochIndx);
        tryAddSurfaceByEpoch(epochIndx + 1);

    }

    WorkSet mask = WF_None;
    if (addedMosaic) {
        mask |= WF_Mosaic;
    }
    if (addedSurface) {
        mask |= WF_Surface;
    }
    if (toMask(mask) != 0) {
        scheduleLatest(mask);
    }
}

void DataProcessor::updateDatasetSpatialIndexingState()
{
    if (!datasetPtr_) {
        return;
    }

    bool sonarEnabled = true;
    bool dimRectEnabled = true;
    bool chunkedCatchup = false;

    if (datasetState_ != 2) {
        sonarEnabled = updateBottomTrack_ || updateSurface_ || updateIsobaths_ || updateMosaic_;
        dimRectEnabled = updateSurface_ || updateIsobaths_ || updateMosaic_;
        chunkedCatchup = true;
    }

    QMetaObject::invokeMethod(datasetPtr_, "setSpatialIndexingEnabled", Qt::QueuedConnection,
                              Q_ARG(bool, sonarEnabled),
                              Q_ARG(bool, dimRectEnabled),
                              Q_ARG(bool, chunkedCatchup));
}

void DataProcessor::onDatasetStateChanged(int state)
{
    if (datasetState_ == state) {
        return;
    }

    datasetState_ = state;

    updateDatasetSpatialIndexingState();
    updateDataProcType();
}

bool DataProcessor::isDbReady() const noexcept
{
    return dbIsReady_.load(std::memory_order_relaxed);
}

void DataProcessor::onDbSaveTiles(const QHash<TileKey, SurfaceTile> &tiles)
{
    if (shuttingDown_.load() || suppressResults_.load()) {
        return;
    }
    // FAKE_COORDS + bounded window: don't persist the rolling-window state. Without this the
    // DB would gradually accept (and later replay) snapshots that contradict the gate logic.
    // Hot cache needs an ACK to release the blocked nodes, so we still drive the save-cycle —
    // just without actually writing anywhere.
    if (activeZeroing_ && mosaicFakeCoordsLastN_ > 0) {
        QVector<TileKey> ackKeys;
        ackKeys.reserve(tiles.size());
        for (auto it = tiles.cbegin(); it != tiles.cend(); ++it) {
            ackKeys.append(it.key());
        }
        hotCache_.onSendSavedTiles(ackKeys);
        return;
    }

    openDB();

    emit dbSaveTiles(engineVer_, tiles, true, defaultTileSidePixelSize, defaultTileHeightMatrixRatio);
}

void DataProcessor::notifyPrefetchProgress()
{
    QMutexLocker lk(&prefetchMu_);
    prefetchTick_.fetch_add(1, std::memory_order_relaxed);
    prefetchCv_.wakeAll();
}

void DataProcessor::clearDbNotFoundCache()
{
    dbNotFoundIndxs_.clear();
    dbNotFoundOrder_.clear();
    dbNotFoundPos_.clear();
}

void DataProcessor::enqueueSurfaceMissingForZoom(int zoom)
{
    if (!updateSurface_) {
        return;
    }

    int actualZoom = zoom;
    if (actualZoom <= 0) {
        actualZoom = zoomFromMpp(tileResolution_);
    }
    if (actualZoom <= 0) {
        return;
    }

    auto& processed = surfaceTaskEpochIndxsByZoom_[actualZoom];
    const auto& manualPending = surfaceManualEpochIndxsByZoom_[actualZoom];

    for (int idx : std::as_const(vertIndxsFromBottomTrack_)) {
        if (processed.contains(idx) || manualPending.contains(idx)) {
            continue;
        }
        pendingSurfaceIndxs_.insert(qMakePair('0', idx));
    }
}

QVector<QPair<int, QSet<TileKey>>> DataProcessor::collectEpochsForTiles(int zoom, const QSet<TileKey> &tiles) const
{
    int cZoom = zoom - 1;

    QVector<QPair<int, QSet<TileKey>>> result;
    if (tiles.isEmpty()) {
        return result;
    }

    if (cZoom < 0 || cZoom >= tileEpochIndxsByZoom_.size()) {
        return result;
    }

    const auto& indexForZoom = tileEpochIndxsByZoom_.at(cZoom);
    if (indexForZoom.isEmpty()) {
        return result;
    }

    QMap<int, QSet<TileKey>> tilesByEpoch;

    for (const TileKey& tk : tiles) {
        auto it = indexForZoom.constFind(tk);
        if (it == indexForZoom.cend()) {
            continue;
        }

        const QVector<int>& epochList = it.value();
        for (int epochIndx : epochList) {
                tilesByEpoch[epochIndx].insert(tk);
        }
    }

    result.reserve(tilesByEpoch.size());
    for (auto it = tilesByEpoch.cbegin(); it != tilesByEpoch.cend(); ++it) {
        result.push_back(QPair<int, QSet<TileKey>>(it.key(), it.value()));
    }

    return result;
}

QSet<int> DataProcessor::collectEpochsForTilesSet(int zoom, const QSet<TileKey> &tiles) const
{
    int cZoom = zoom - 1;

    QSet<int> result;
    if (tiles.isEmpty()) {
        return result;
    }

    if (cZoom < 0 || cZoom >= tileEpochIndxsByZoom_.size()) {
        return result;
    }

    const auto& indexForZoom = tileEpochIndxsByZoom_.at(cZoom);
    if (indexForZoom.isEmpty()) {
        return result;
    }

    for (const TileKey& tk : tiles) {
        auto it = indexForZoom.constFind(tk);
        if (it == indexForZoom.cend()) {
            continue;
        }
        const QVector<int>& epochList = it.value();
        for (int epochIndx : epochList) {
            result.insert(epochIndx);
        }
    }

    return result;
}

QSet<int> DataProcessor::collectSurfaceEpochsForTilesSet(int zoom, const QSet<TileKey>& tiles) const
{
    QSet<int> visibleEpochs = collectEpochsForTilesSet(zoom, tiles);
    if (visibleEpochs.isEmpty() || epochToBottomTrackVertIndx_.isEmpty()) {
        visibleEpochs.clear();
        return visibleEpochs;
    }

    QSet<int> result;
    result.reserve(visibleEpochs.size() * 2);
    for (int epochIdx : std::as_const(visibleEpochs)) {
        // tileEpochIndxsByZoom_ is segment-based (epoch i stores coverage for segment i -> i+1),
        // while surface processing is vertex-based. Include both segment endpoints.
        const auto vertIt0 = epochToBottomTrackVertIndx_.constFind(epochIdx);
        if (vertIt0 != epochToBottomTrackVertIndx_.cend()) {
            const int vertIdx = vertIt0.value();
            if (vertIndxsFromBottomTrack_.contains(vertIdx)) {
                result.insert(vertIdx);
            }
        }
        const auto vertIt1 = epochToBottomTrackVertIndx_.constFind(epochIdx + 1);
        if (vertIt1 != epochToBottomTrackVertIndx_.cend()) {
            const int vertIdx = vertIt1.value();
            if (vertIndxsFromBottomTrack_.contains(vertIdx)) {
                result.insert(vertIdx);
            }
        }
    }
    return result;
}

QSet<int> DataProcessor::collectVisibleSurfaceEpochsSet(int zoom) const
{
    int actualZoom = zoom;
    if (actualZoom <= 0) {
        actualZoom = zoomFromMpp(tileResolution_);
    }
    return collectSurfaceEpochsForTilesSet(actualZoom, lastVisTileKeys_);
}

void DataProcessor::updateDataProcType()
{
    if (datasetState_ == 0 || datasetState_ == 1) {
        defProcType_ = true;
    }
    if (datasetState_ == 2) {
        defProcType_ = false;
    }

    pendingWorkTimer_.setInterval(defProcType_ ? 333 : 10);
}

void DataProcessor::onDbTilesLoadedForZoom(int zoom, const QList<DbTile>& dbTiles)
{
    return; // TODO: delete this

    if (shuttingDown_.load() || suppressResults_.load()) {
        dbReaderInWork_ = false;
        dbInWorkKeys_.clear();
        notifyPrefetchProgress();
        return;
    }

    qDebug() << "DataProcessor::onDbTilesLoadedForZoom size" << dbTiles.size();
    dbReaderInWork_ = false;

    if (zoom != lastDataZoomIndx_) {
        return;
    }

    if (!dbTiles.isEmpty()) {
        // можно реализовать массовую подгрузку по zoom, но сейчас используем по-ключевую
        return;
    }

    //  иначе расчёт по всем эпохам
    emit isobathsProcessingCleared();
    emit surfaceProcessingCleared();
    emit mosaicProcessingCleared();

    for (auto it = epIndxsFromBottomTrack_.cbegin(); it != epIndxsFromBottomTrack_.cend(); ++it) {
        pendingMosaicIndxs_.insert(*it);
    }
    enqueueSurfaceMissingForZoom(lastDataZoomIndx_);
    pendingIsobathsWork_ = true;

    QMetaObject::invokeMethod(worker_, "setMosaicTileResolution", Qt::QueuedConnection, Q_ARG(float, tileResolution_));
    scheduleLatest(WorkSet(WF_All), /*replace*/true);
}

void DataProcessor::onDbAnyTileForZoom(int zoom, bool exists)
{
    Q_UNUSED(zoom)

    if (shuttingDown_.load() || suppressResults_.load()) {
        return;
    }

    //qDebug() << "DataProcessor::onDbAnyTileForZoom, zoom" << zoom << "exist" << exists;

    if (exists) {
        pumpVisible();
    }
    else {
        //tryCalcTiles();
    }
}

void DataProcessor::postTraceLines(const QVector3D &leftBeg, const QVector3D &leftEnd, const QVector3D &rightBeg, const QVector3D &rightEnd, int epochIndex)
{
    emit sendTraceLines(leftBeg, leftEnd, rightBeg, rightEnd, epochIndex);
}
