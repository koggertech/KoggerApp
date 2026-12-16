#include "scene3d_view.h"
#include <cmath>
#include <algorithm>
#include <memory.h>
#include <math.h>
#include <algorithm>
#include <QOpenGLFramebufferObject>
#include <QQuickWindow>
#include <QDateTime>
#include <QVector3D>
#include <QLineF>
#include <QDebug>
#include <QtGlobal>
#include "scene3d_renderer.h"
#include "controllers/ruler_controller.h"
#include "controllers/usbl_layer_controller.h"
#include "dataset.h"
#include "map_defs.h"
#include "data_processor_defs.h"
#include "data_processor.h"

#include "core.h"
#include "themes.h"
#include <QVariantAnimation>
#include <QTimer>
#include "animation_specs.h"
#include <QEasingCurve>
extern Core core;

namespace {
constexpr float kVerticalScaleMin = 0.05f;
constexpr float kVerticalScaleMax = 10.0f;
constexpr float kMaxPitchDeg = 40.0f;
constexpr int kFollowFrameMs = 16;
constexpr qint64 kFollowNotifyMs = 100;
constexpr qint64 kFollowStaleMs = 2000;
constexpr float kFollowMaxSegmentS = 1.0f;
constexpr float kFollowIntervalBlend = 0.25f;
constexpr float kFollowSettleM = 0.01f;
constexpr float kFollowSettleRad = 0.001f;
constexpr float kNavigatorBoatFrameFraction = 0.6f;

struct ZoomDistanceRange {
    float min;
    float max;
};

static inline ZoomDistanceRange zoomDistanceRangeFor(int zoom)
{
    constexpr float kZoom2Max = 80.0f;
    constexpr float kZoom3Max = 200.0f;
    constexpr float kZoom4Max = 400.0f;
    constexpr float kZoom5Max = 800.0f;

    if (zoom <= 2) {
        return {0.0f, kZoom2Max};
    }
    if (zoom == 3) {
        return {kZoom2Max, kZoom3Max};
    }
    if (zoom == 4) {
        return {kZoom3Max, kZoom4Max};
    }
    if (zoom == 5) {
        return {kZoom4Max, kZoom5Max};
    }

    float minDist = kZoom5Max;
    if (zoom > 6) {
        minDist *= std::pow(2.0f, static_cast<float>(zoom - 6));
    }
    float maxDist = minDist * 2.0f;
    return {minDist, maxDist};
}

static inline float zoomDistanceMid(const ZoomDistanceRange& range)
{
    return range.min + (range.max - range.min) * 0.5f;
}

static inline float clampShadowFactor(float value, float fallback)
{
    if (!std::isfinite(value)) {
        return fallback;
    }
    return qBound(0.0f, value, 1.0f);
}

constexpr qreal kWheelDeltaUnit = 120.0;
constexpr qreal kWheelMaxSteps = 8.0;
constexpr qreal kPinchScaleToSteps = 12.0;
constexpr qreal kPinchMaxSteps = 2.0;
constexpr qreal kPinchTiltSpeedBoost = 2.5;
constexpr qreal kPinchPauseRotateDeg = 5.0;

static bool resolvePerspectiveByGround(float distToGround, float edge, bool wasPerspective)
{
    const float hysteresis = std::max(10.0f, edge * 0.02f);
    const float enterPerspective = edge - hysteresis;
    const float exitPerspective = edge + hysteresis;
    if (wasPerspective) {
        return distToGround < exitPerspective;
    }
    return distToGround < enterPerspective;
}

} // namespace

GraphicsScene3dView::GraphicsScene3dView() :
    QQuickFramebufferObject(),
    m_axesThumbnailCamera(std::make_shared<Camera>()),
    m_rayCaster(std::make_shared<RayCaster>()),
    //isobathsView_(std::make_shared<IsobathsView>()),
    surfaceView_(std::make_shared<SurfaceView>()),
    imageView_(std::make_shared<ImageView>()),
    mapView_(std::make_shared<MapView>(this)),
    contacts_(std::make_shared<Contacts>(this)),
    rulerTool_(std::make_shared<RulerTool>(this)),
    geoJsonLayer_(std::make_shared<GeoJsonLayer>(this)),
    geoJsonController_(new GeoJsonController(this)),
    missionLayer_(std::make_shared<MissionLayer>(this)),
    missionRunLayer_(std::make_shared<MissionLayer>(this)),
    boatTrack_(std::make_shared<BoatTrack>(this, this)),
    m_bottomTrack(std::make_shared<BottomTrack>(this, this)),
    m_polygonGroup(std::make_shared<PolygonGroup>()),
    m_pointGroup(std::make_shared<PointGroup>()),
    m_coordAxes(std::make_shared<CoordinateAxes>()),
    m_planeGrid(std::make_shared<PlaneGrid>()),
    navigationArrow_(std::make_shared<NavigationArrow>()),
    usblLayer_(std::make_shared<UsblLayer>()),
    wasMoved_(false),
    wasMovedMouseButton_(Qt::MouseButton::NoButton),
    qmlRootObject_(nullptr),
    switchedToBottomTrackVertexComboSelectionMode_(false),
    needToResetStartPos_(false),
    lastCameraDist_(0.0f),
    trackLastData_(false),
    gridVisibility_(true),
    useAngleLocation_(false),
    navigatorViewLocation_(false),
    isNorth_(false),
    testingTimer_(nullptr),
    compass_(false),
    compassPos_(1),
    compassSize_(1),
    shadowsEnabled_(true),
    shadowVector_(QVector3D(0.40f, 0.40f, 0.40f)),
    shadowIntensity_(1.00f),
    shadowAmbient_(0.35f),
    shadowHighlight_(0.70f),
    planeGridType_(true),
    dataZoomIndx_(-1),
    cameraIsMoveUp_(false),
    lastMinX_(std::numeric_limits<float>::max()),
    lastMaxX_(std::numeric_limits<float>::lowest()),
    lastMinY_(std::numeric_limits<float>::max()),
    lastMaxY_(std::numeric_limits<float>::lowest()),
    isUpdateMosaic_(false),
    isUpdateSurface_(false)
{
    m_camera = std::make_shared<Camera>(this);
    lastCameraDist_ = m_camera->distForMapView();
    refreshSceneContentVisible();

    setObjectName("GraphicsScene3dView");
    setMirrorVertically(true);
    setAcceptedMouseButtons(Qt::AllButtons);

    connect(&theme, &Themes::changed, this, [this]() { QQuickFramebufferObject::update(); });

    m_camera->setCameraListener(m_axesThumbnailCamera.get());

    boatTrack_->setColor({80,0,180});
    boatTrack_->setWidth(6.0f);

    imageView_->setView(this);

    //QObject::connect(isobathsView_.get(), &IsobathsView::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(surfaceView_.get(), &SurfaceView::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(imageView_.get(), &ImageView::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(mapView_.get(), &MapView::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(contacts_.get(), &Contacts::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(rulerTool_.get(), &RulerTool::changed, this, &QQuickFramebufferObject::update);
    ruler_ = new RulerController(this, rulerTool_.get(), this);
    usblLayerController_ = new UsblLayerController(this, usblLayer_.get(), this);
    QObject::connect(geoJsonLayer_.get(), &GeoJsonLayer::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(&core, &Core::languageChanged, this, &QQuickFramebufferObject::update);
    QObject::connect(geoJsonController_, &GeoJsonController::documentChanged, this, [this]() {
        geoJsonRenderDirty_ = true;
        rebuildGeoJsonLayerIfNeeded();
        QQuickFramebufferObject::update();
    });
    QObject::connect(geoJsonController_, &GeoJsonController::selectionChanged, this, [this]() {
        geoJsonRenderDirty_ = true;
        rebuildGeoJsonLayerIfNeeded();
        QQuickFramebufferObject::update();
    });
    QObject::connect(geoJsonController_, &GeoJsonController::fileLoaded, this, [this](const QString& path) {
        const auto visible = geoJsonController_->visibleFeatures();
        qDebug() << "[GeoJSON] file loaded:" << path << "features:" << visible.size();

        if (!geoJsonEnabled_) {
            return;
        }

        bool datasetHasRef = false;
        if (datasetPtr_) {
            const auto ref = datasetPtr_->getLlaRef();
            datasetHasRef = ref.isInit;
        }

        // If there is no dataset LLARef, recenter camera reference to the file location so geometry isn't millions of meters away.
        if (!datasetHasRef) {
            for (const auto* f : visible) {
                if (!f || f->coords.isEmpty()) {
                    continue;
                }
                const auto& c = f->coords.first();
                LLA lla(c.lat, c.lon, c.hasZ ? c.z : 0.0);
                LLARef ref(lla);
                m_camera->datasetLlaRef_ = ref;
                m_camera->viewLlaRef_ = ref;
                refreshSceneContentVisible();
                qDebug() << "[GeoJSON] set view/dataset LLARef to" << lla.latitude << lla.longitude;
                break;
            }
        }

        geoJsonRenderDirty_ = true;
        rebuildGeoJsonLayerIfNeeded();
        geojsonFitInView();
    });

    geoJsonLayer_->setVisible(false);
    missionController_ = new MissionController(this, missionLayer_.get(), this);
    QObject::connect(missionLayer_.get(), &MissionLayer::changed, this, &QQuickFramebufferObject::update);
    missionRunController_ = new MissionRunController(this, missionRunLayer_.get(), this);
    QObject::connect(missionRunLayer_.get(), &MissionLayer::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(boatTrack_.get(), &BoatTrack::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(m_bottomTrack.get(), &BottomTrack::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(m_polygonGroup.get(), &PolygonGroup::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(m_pointGroup.get(), &PointGroup::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(m_coordAxes.get(), &CoordinateAxes::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(m_planeGrid.get(), &PlaneGrid::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(navigationArrow_.get(), &NavigationArrow::changed, this, &QQuickFramebufferObject::update);
    QObject::connect(usblLayer_.get(), &UsblLayer::changed, this, &QQuickFramebufferObject::update);

    //QObject::connect(isobathsView_.get(), &IsobathsView::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(surfaceView_.get(), &SurfaceView::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(imageView_.get(), &ImageView::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(mapView_.get(), &MapView::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(contacts_.get(), &Contacts::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(m_bottomTrack.get(), &BottomTrack::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(m_polygonGroup.get(), &PolygonGroup::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(m_pointGroup.get(), &PointGroup::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(m_coordAxes.get(), &CoordinateAxes::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(boatTrack_.get(), &PlaneGrid::boundsChanged, this, &GraphicsScene3dView::updateBounds);
    QObject::connect(navigationArrow_.get(), &NavigationArrow::boundsChanged, this, &GraphicsScene3dView::updateBounds);

    applyShadowSettingsToSceneRenderObjects();
    updatePlaneGrid();

    followResumeTimer_ = new QTimer(this);
    followResumeTimer_->setSingleShot(true);
    followResumeTimer_->setInterval(5000);
    QObject::connect(followResumeTimer_, &QTimer::timeout, this, &GraphicsScene3dView::beginFollowReturn);

    wheelZoomTimer_ = new QTimer(this);
    wheelZoomTimer_->setInterval(16);
    wheelZoomTimer_->setTimerType(Qt::PreciseTimer);
    QObject::connect(wheelZoomTimer_, &QTimer::timeout, this, [this]() { stepWheelZoom(); });

    keyNudgeTimer_ = new QTimer(this);
    keyNudgeTimer_->setInterval(16);
    keyNudgeTimer_->setTimerType(Qt::PreciseTimer);
    QObject::connect(keyNudgeTimer_, &QTimer::timeout, this, [this]() { stepKeyNudge(); });

    followFrameTimer_ = new QTimer(this);
    followFrameTimer_->setInterval(kFollowFrameMs);
    followFrameTimer_->setTimerType(Qt::PreciseTimer);
    QObject::connect(followFrameTimer_, &QTimer::timeout, this, [this]() { stepFollow(); });

    followTickTimer_ = new QTimer(this);
    followTickTimer_->setInterval(250);
    QObject::connect(followTickTimer_, &QTimer::timeout, this, [this]() { emit followReturnStateChanged(); });

    positionsLiveTimer_ = new QTimer(this);
    positionsLiveTimer_->setSingleShot(true);
    positionsLiveTimer_->setInterval(3000);
    QObject::connect(positionsLiveTimer_, &QTimer::timeout, this, [this]() {
        positionsLive_ = false;
        if (followSuspended_ && !contactFollowPending_) {
            cancelFollowReturn();
        }
    });

#ifdef SCENE_TESTING
    initAutoDistTimer();
#endif
}

GraphicsScene3dView::~GraphicsScene3dView()
{
#ifdef SCENE_TESTING
    testingTimer_->stop();
    delete testingTimer_;
#endif
}

QQuickFramebufferObject::Renderer *GraphicsScene3dView::createRenderer() const
{
    return new GraphicsScene3dView::InFboRenderer();
}

std::shared_ptr<BoatTrack> GraphicsScene3dView::getBoatTrackPtr() const
{
    return boatTrack_;
}

std::shared_ptr<BottomTrack> GraphicsScene3dView::bottomTrack() const
{
    return m_bottomTrack;
}

//std::shared_ptr<IsobathsView> GraphicsScene3dView::getIsobathsViewPtr() const
//{
//    return isobathsView_;
//}

std::shared_ptr<SurfaceView> GraphicsScene3dView::getSurfaceViewPtr() const
{
    return surfaceView_;
}

std::shared_ptr<ImageView> GraphicsScene3dView::getImageViewPtr() const
{
    return imageView_;
}

std::shared_ptr<MapView> GraphicsScene3dView::getMapViewPtr() const
{
    return mapView_;
}

std::shared_ptr<Contacts> GraphicsScene3dView::getContactsPtr() const
{
    return contacts_;
}

std::shared_ptr<RulerTool> GraphicsScene3dView::getRulerToolPtr() const
{
    return rulerTool_;
}

std::shared_ptr<GeoJsonLayer> GraphicsScene3dView::getGeoJsonLayerPtr() const
{
    return geoJsonLayer_;
}

std::shared_ptr<PointGroup> GraphicsScene3dView::pointGroup() const
{
    return m_pointGroup;
}

std::shared_ptr<PolygonGroup> GraphicsScene3dView::polygonGroup() const
{
    return m_polygonGroup;
}

std::shared_ptr<NavigationArrow> GraphicsScene3dView::getNavigationArrowPtr() const
{
    return navigationArrow_;
}

std::weak_ptr<GraphicsScene3dView::Camera> GraphicsScene3dView::camera() const
{
    return m_camera;
}

float GraphicsScene3dView::verticalScale() const
{
    return m_verticalScale;
}

bool GraphicsScene3dView::sceneBoundingBoxVisible() const
{
    return m_isSceneBoundingBoxVisible;
}

bool GraphicsScene3dView::cameraPerspective() const
{
    return m_camera ? m_camera->getIsPerspective() : false;
}

bool GraphicsScene3dView::updateSurface() const
{
    return isUpdateSurface_;
}

Dataset *GraphicsScene3dView::dataset() const
{
    return datasetPtr_;
}

void GraphicsScene3dView::clear(bool cleanMap)
{
    //isobathsView_->clear();
    surfaceView_->clear();
    contacts_->clear();
    ruler_->clear();
    usblLayerController_->clear();
    imageView_->clear();//
    if (cleanMap) {
        mapView_->clear();
    }
    boatTrack_->clearData();
    m_bottomTrack->clearData();
    m_polygonGroup->clearData();
    m_pointGroup->clearData();
    navigationArrow_->clearData();
    m_planeGrid->clear();
    m_bounds = Cube();

    //setMapView();
    updateBounds();

    lastMinX_ = std::numeric_limits<float>::max();
    lastMaxX_ = std::numeric_limits<float>::lowest();
    lastMinY_ = std::numeric_limits<float>::max();
    lastMaxY_ = std::numeric_limits<float>::lowest();

    lastVisTileKeys_.clear();
    dataZoomIndx_ = -1; // force zoom sync to data-processor on next camera update
    setSyncEpochIndex(-1);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::clearSurfaceViewRender()
{
    if (surfaceView_) {
        surfaceView_->clear();
    }

    m_bounds = Cube();
    updateBounds();

    lastMinX_ = std::numeric_limits<float>::max();
    lastMaxX_ = std::numeric_limits<float>::lowest();
    lastMinY_ = std::numeric_limits<float>::max();
    lastMaxY_ = std::numeric_limits<float>::lowest();

    lastVisTileKeys_.clear();
    dataZoomIndx_ = -1; // force zoom sync to data-processor on next camera update

    QQuickFramebufferObject::update();
}

QVector3D GraphicsScene3dView::calculateIntersectionPoint(const QVector3D &rayOrigin, const QVector3D &rayDirection, float planeZ) const
{
    QVector3D retVal;

    if (qAbs(rayDirection.z()) < 1e-6) {
        return retVal;
    }
    const float t = (planeZ - rayOrigin.z()) / rayDirection.z();

    if (t < 0) {
        return retVal;
    }
    retVal = rayOrigin + rayDirection * t;

    return retVal;
}

bool GraphicsScene3dView::tryProjectScreenToPlane(qreal x, qreal y, float planeZ, QVector3D& outPoint) const
{
    outPoint = QVector3D();

    if (!m_camera) {
        return false;
    }

    const QRect viewport = QRect(0, 0, static_cast<int>(width()), static_cast<int>(height()));
    if (viewport.isEmpty()) {
        return false;
    }

    const qreal clampedX = qBound(0.0, x, static_cast<qreal>(width()));
    const qreal clampedY = qBound(0.0, y, static_cast<qreal>(height()));
    const float screenX = static_cast<float>(clampedX);
    const float screenY = static_cast<float>(height() - clampedY);
    QMatrix4x4 liveModel;
    liveModel.scale(1.0f, 1.0f, m_verticalScale);
    const QMatrix4x4 viewModel = m_camera->m_view * liveModel;

    auto isFinitePoint = [](const QVector3D& point) {
        return std::isfinite(point.x()) && std::isfinite(point.y()) && std::isfinite(point.z());
    };

    // Use the same ray->plane intersection for both perspective and ortho.
    // In ortho, unproject(z=0) alone drifts with near/far changes during zoom.
    const QVector3D rayOrigin = QVector3D(screenX, screenY, -1.0f).unproject(viewModel, m_projection, viewport);
    const QVector3D rayEnd = QVector3D(screenX, screenY, 1.0f).unproject(viewModel, m_projection, viewport);
    const QVector3D rayVector = rayEnd - rayOrigin;
    const float rayLengthSq = QVector3D::dotProduct(rayVector, rayVector);
    if (!std::isfinite(rayLengthSq) || rayLengthSq < 1e-12f) {
        return false;
    }

    if (qAbs(rayVector.z()) < 1e-6f) {
        return false;
    }

    // Use infinite line intersection, not forward ray only:
    // during projection switches near/far unproject direction can flip.
    const float t = (planeZ - rayOrigin.z()) / rayVector.z();
    if (!std::isfinite(t) || std::fabs(t) > 1e8f) {
        return false;
    }

    const QVector3D point = rayOrigin + rayVector * t;
    if (!isFinitePoint(point)) {
        return false;
    }

    outPoint = point;
    return true;
}

void GraphicsScene3dView::zoomAroundScreenAnchor(qreal delta, const QPointF& anchorPos)
{
    if (!m_camera) {
        return;
    }

    const qreal clampedX = qBound(0.0, anchorPos.x(), static_cast<qreal>(width()));
    const qreal clampedY = qBound(0.0, anchorPos.y(), static_cast<qreal>(height()));
    const QPointF clampedAnchor(clampedX, clampedY);

    updateProjection();
    QVector3D beforePoint;
    const bool hasBeforePoint = tryProjectScreenToPlane(clampedAnchor.x(), clampedAnchor.y(), 0.0f, beforePoint);
    const bool prePerspective = m_camera->getIsPerspective();
    const LLARef preRef = m_camera->viewLlaRef_;

    m_camera->zoom(delta);

    if (!hasBeforePoint) {
        return;
    }

    const bool postPerspective = m_camera->getIsPerspective();
    const LLARef postRef = m_camera->viewLlaRef_;
    // On projection transition keep legacy center-zoom to avoid jump.
    if (prePerspective != postPerspective) {
        return;
    }

    QVector3D afterPoint;
    if (!tryProjectScreenToPlane(clampedAnchor.x(), clampedAnchor.y(), 0.0f, afterPoint)) {
        return;
    }

    QVector2D lookAtDelta(0.0f, 0.0f);
    bool hasLookAtDelta = false;
    if ((preRef == postRef) && (prePerspective == postPerspective)) {
        lookAtDelta = QVector2D(beforePoint.x() - afterPoint.x(),
                                beforePoint.y() - afterPoint.y());
        hasLookAtDelta = true;
    }
    else if (preRef.isInit && postRef.isInit) {
        NED beforeNedPre(beforePoint.x(), beforePoint.y(), 0.0);
        LLA beforeLla(&beforeNedPre, &preRef, prePerspective);
        if (beforeLla.isCoordinatesValid()) {
            NED beforeNedPost(&beforeLla, &postRef, postPerspective);
            if (std::isfinite(beforeNedPost.n) && std::isfinite(beforeNedPost.e)) {
                lookAtDelta = QVector2D(static_cast<float>(beforeNedPost.n) - afterPoint.x(),
                                        static_cast<float>(beforeNedPost.e) - afterPoint.y());
                hasLookAtDelta = true;
            }
        }
    }

    if (!hasLookAtDelta) {
        return;
    }

    const float deltaLen = lookAtDelta.length();
    const float maxDelta = std::max(5000.0f, m_camera->distForMapView() * 100.0f);
    if (!std::isfinite(deltaLen) || deltaLen > maxDelta) {
        return;
    }

    m_camera->m_lookAt.setX(m_camera->m_lookAt.x() + lookAtDelta.x());
    m_camera->m_lookAt.setY(m_camera->m_lookAt.y() + lookAtDelta.y());
    m_camera->updateViewMatrix();
    updateProjection();
}

void GraphicsScene3dView::switchToBottomTrackVertexComboSelectionMode(qreal x, qreal y)
{
    switchedToBottomTrackVertexComboSelectionMode_ = true;

    m_bottomTrack->resetVertexSelection();
    boatTrack_->clearSelectedEpoch();
    setSyncEpochIndex(-1);
    lastMode_ = m_mode;
    m_mode = ActiveMode::BottomTrackVertexComboSelectionMode;
    m_comboSelectionRect.setTopLeft({ static_cast<int>(x), static_cast<int>(height() - y) });
    m_comboSelectionRect.setBottomRight({ static_cast<int>(x), static_cast<int>(height() - y) });

}

void GraphicsScene3dView::mousePressTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, Qt::Key keyboardKey)
{
    Q_UNUSED(keyboardKey)

    wasMoved_ = false;
    clearComboSelectionRect();
    cancelCameraPoseAnim();
    cancelWheelZoom();
    cancelKeyNudge();

    compassPressed_ = false;
    if (compass_ && mouseButton.testFlag(Qt::MouseButton::LeftButton) && !compassRect_.isEmpty()) {
        constexpr qreal kCompassHitFactor = 0.75;
        const QPointF c = compassRect_.center();
        const qreal radius = compassRect_.width() * 0.5 * kCompassHitFactor;
        const qreal dx = x - c.x();
        const qreal dy = y - c.y();
        compassPressed_ = (radius > 0.0 && (dx * dx + dy * dy) <= radius * radius);
    }

    if (missionEditorActive_) {
        if (mouseButton == Qt::MouseButton::RightButton) {
            QQuickFramebufferObject::update();
            return;
        }
        if (mouseButton.testFlag(Qt::MouseButton::LeftButton) && missionController_->onPress(x, y)) {
            missionBlockCameraMove_ = true;
            QQuickFramebufferObject::update();
            return;
        }
    }

    const bool goToArmed = missionRunController_->goToArmed();

    if (geoJsonEnabled_ && !goToArmed) {
        if (mouseButton == Qt::MouseButton::RightButton) {
            // right-click menu is handled in QML
            QQuickFramebufferObject::update();
            return;
        }

        const auto tool = static_cast<GeoJsonController::Tool>(geoJsonController_->tool());
        if (mouseButton.testFlag(Qt::MouseButton::LeftButton) && tool == GeoJsonController::Select) {
            const QString currentId = geoJsonController_->selectedFeatureId();
            QString fid;
            int vid = -1;
            QVector3D world;
            if (pickGeoJsonVertex(x, y, fid, vid, world)) {
                geoJsonController_->selectVertex(fid, vid);
                if (fid != currentId) {
                    geoJsonBlockCameraMove_ = true;
                    geoJsonRenderDirty_ = true;
                    QQuickFramebufferObject::update();
                    return;
                }
                geoJsonDragging_ = true;
                geoJsonDragFeatureId_ = std::move(fid);
                geoJsonDragVertexIndex_ = vid;
                geoJsonDragPlaneZ_ = world.z();
                geoJsonRenderDirty_ = true;
                QQuickFramebufferObject::update();
                return;
            }

            QString segFid;
            int insertIndex = -1;
            QVector3D midWorld;
            if (pickGeoJsonSegmentMidpoint(x, y, segFid, insertIndex, midWorld)) {
                if (segFid != currentId) {
                    geoJsonController_->selectFeature(segFid);
                    geoJsonBlockCameraMove_ = true;
                    geoJsonRenderDirty_ = true;
                    QQuickFramebufferObject::update();
                    return;
                }
                int newIndex = -1;
                if (geoJsonController_->insertVertex(segFid, insertIndex, sceneToGeojson(midWorld), &newIndex)) {
                    geoJsonController_->selectVertex(segFid, newIndex);
                    geoJsonDragging_ = true;
                    geoJsonDragFeatureId_ = std::move(segFid);
                    geoJsonDragVertexIndex_ = newIndex;
                    geoJsonDragPlaneZ_ = midWorld.z();
                    geoJsonRenderDirty_ = true;
                    QQuickFramebufferObject::update();
                    return;
                }
            }

            QString hitFid;
            if (pickGeoJsonFeature(x, y, hitFid)) {
                geoJsonController_->selectFeature(hitFid);
                geoJsonBlockCameraMove_ = true;
                geoJsonRenderDirty_ = true;
                QQuickFramebufferObject::update();
                return;
            }

            geoJsonController_->selectVertex(QString(), -1);
        }
    }

    if (mouseButton == Qt::MouseButton::RightButton) {
        if (ruler_->enabled()) {
            QQuickFramebufferObject::update();
            return;
        }
    }

    if (mouseButton == Qt::MouseButton::RightButton && !goToArmed && !contactPlacementArmed_) {
        switchToBottomTrackVertexComboSelectionMode(x, y);
    }

    m_camera->m_lookAtSave = m_camera->m_lookAt;

    if (mouseButton.testFlag(Qt::MouseButton::LeftButton))
        contacts_->mouseMoveEvent(mouseButton, x, y);

    m_startMousePos = { x, y };
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::mouseMoveTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, Qt::Key keyboardKey)
{
    bool cameraWasMoved{ false };
    if (needToResetStartPos_) {
        m_camera->m_lookAtSave = m_camera->m_lookAt;
        m_startMousePos = QPointF(x, y);
        needToResetStartPos_ = false;
    }

    if (mouseButton == Qt::MouseButton::NoButton)
        contacts_->mouseMoveEvent(mouseButton, x, y);

    // movement threshold for sync
    if (!wasMoved_) {
        double dist{ std::sqrt(std::pow(x - m_startMousePos.x(), 2) + std::pow(y - m_startMousePos.y(), 2)) };
        if (dist > mouseThreshold_) {
            wasMoved_ = true;
            if (wasMovedMouseButton_ != mouseButton)
                wasMovedMouseButton_ = mouseButton;
            if (mouseButton != Qt::MouseButton::NoButton)
                contacts_->mouseMoveEvent(Qt::MouseButton::NoButton, -1.0, -1.0);
        }
    }

    // ray for marker
    auto toOrig = QVector3D(x, height() - y, -1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
    auto toEnd = QVector3D(x, height() - y, 1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
    auto toDir = (toEnd - toOrig).normalized();
    auto to = calculateIntersectionPoint(toOrig, toDir, 0);
    m_ray.setOrigin(toOrig);
    m_ray.setDirection(toDir);

    if (missionEditorActive_) {
        if (missionController_->dragging() && mouseButton.testFlag(Qt::LeftButton)) {
            QVector3D p;
            if (tryProjectScreenToPlane(x, y, 0.0f, p)) {
                missionController_->onDrag(p);
            }
            m_lastMousePos = { x, y };
            QQuickFramebufferObject::update();
            return;
        }
        if (missionBlockCameraMove_ && mouseButton.testFlag(Qt::LeftButton)) {
            m_lastMousePos = { x, y };
            QQuickFramebufferObject::update();
            return;
        }
    }

    if (geoJsonEnabled_ && !missionRunController_->goToArmed()) {
        if (geoJsonDragging_ && mouseButton.testFlag(Qt::LeftButton)) {
            const auto movedWorld = calculateIntersectionPoint(toOrig, toDir, geoJsonDragPlaneZ_);
            geoJsonController_->updateVertex(geoJsonDragFeatureId_, geoJsonDragVertexIndex_, sceneToGeojson(movedWorld));
            geoJsonRenderDirty_ = true;
            QQuickFramebufferObject::update();
            return;
        }

        const auto tool = static_cast<GeoJsonController::Tool>(geoJsonController_->tool());
        if (mouseButton == Qt::MouseButton::NoButton && (tool == GeoJsonController::DrawLine || tool == GeoJsonController::DrawPolygon)) {
            if (!geoJsonController_->draftCoords().isEmpty()) {
                geoJsonController_->setPreview(sceneToGeojson(to));
                geoJsonRenderDirty_ = true;
            }
        }
    }

    ruler_->onMouseMove(mouseButton, x, y);

    if (geoJsonEnabled_ && geoJsonBlockCameraMove_ && mouseButton.testFlag(Qt::LeftButton)) {
        m_lastMousePos = { x, y };
        QQuickFramebufferObject::update();
        return;
    }

    if (switchedToBottomTrackVertexComboSelectionMode_) {
        m_comboSelectionRect.setBottomRight({ static_cast<int>(x), static_cast<int>(height() - y) });
        m_bottomTrack->mouseMoveEvent(mouseButton, x, y);
    }
    else {
#if defined(Q_OS_ANDROID)
        Q_UNUSED(keyboardKey);
        if (mouseButton.testFlag(Qt::LeftButton)) {
            auto fromOrig = QVector3D(m_startMousePos.x(), height() - m_startMousePos.y(), -1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto fromEnd = QVector3D(m_startMousePos.x(), height() - m_startMousePos.y(), 1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto fromDir = (fromEnd - fromOrig).normalized();
            auto from = calculateIntersectionPoint(fromOrig, fromDir , 0);
            m_camera->move(QVector2D(from.x(), from.y()), QVector2D(to.x() ,to.y()));
            cameraWasMoved = true;
        }
#else
        if (mouseButton.testFlag(Qt::LeftButton) && (keyboardKey == Qt::Key_Control)) {
            if (m_camera->getIsPerspective() && !isNorth_) {
                const qreal rotY = missionEditorActive_ ? m_lastMousePos.y() : y;
                m_camera->rotate(QVector2D(m_lastMousePos), QVector2D(x, rotY));
                m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
                m_startMousePos = { x, y };
                cameraWasMoved = true;
            }
        }
        else if (mouseButton.testFlag(Qt::LeftButton)) {
            auto fromOrig = QVector3D(m_startMousePos.x(), height() - m_startMousePos.y(), -1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto fromEnd = QVector3D(m_startMousePos.x(), height() - m_startMousePos.y(), 1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto fromDir = (fromEnd - fromOrig).normalized();
            auto from = calculateIntersectionPoint(fromOrig, fromDir , 0);
            m_camera->move(QVector2D(from.x(), from.y()), QVector2D(to.x() ,to.y()));
            cameraWasMoved = true;
        }
#endif
    }

    m_lastMousePos = { x, y };
    QQuickFramebufferObject::update();

    if (cameraWasMoved) {
        notifyManualCameraInteraction();
        onCameraMoved();
    }
}

void GraphicsScene3dView::mouseReleaseTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, Qt::Key keyboardKey)
{
    Q_UNUSED(keyboardKey);

    if (compassPressed_) {
        compassPressed_ = false;
        if (!wasMoved_ && mouseButton.testFlag(Qt::LeftButton)) {
            resetHeadingToNorth();
            QQuickFramebufferObject::update();
            return;
        }
    }

    clearComboSelectionRect();

    m_lastMousePos = { x, y };

    if (missionEditorActive_) {
        if (mouseButton.testFlag(Qt::LeftButton)) {
            const bool blocked = missionBlockCameraMove_;
            missionBlockCameraMove_ = false;
            QVector3D p;
            const bool hasPoint = tryProjectScreenToPlane(x, y, 0.0f, p);
            missionController_->onRelease(p, hasPoint, wasMoved_ || blocked);
        }
        switchedToBottomTrackVertexComboSelectionMode_ = false;
        wasMoved_ = false;
        wasMovedMouseButton_ = Qt::MouseButton::NoButton;
        QQuickFramebufferObject::update();
        return;
    }

    if (missionRunController_->goToArmed()) {
        if (!wasMoved_ && mouseButton.testFlag(Qt::LeftButton)) {
            missionRunController_->onGoToTap(x, y);
        }
        switchedToBottomTrackVertexComboSelectionMode_ = false;
        wasMoved_ = false;
        wasMovedMouseButton_ = Qt::MouseButton::NoButton;
        QQuickFramebufferObject::update();
        return;
    }

    if (geoJsonEnabled_) {
        if (mouseButton.testFlag(Qt::LeftButton)) {
            geoJsonBlockCameraMove_ = false;
        }

        if (geoJsonDragging_ && mouseButton.testFlag(Qt::LeftButton)) {
            stopGeoJsonDrag();
            geoJsonRenderDirty_ = true;
            QQuickFramebufferObject::update();
            return;
        }

        if (geoJsonIgnoreNextLeftRelease_ && mouseButton.testFlag(Qt::LeftButton)) {
            geoJsonIgnoreNextLeftRelease_ = false;
            QQuickFramebufferObject::update();
            return;
        }

        if (!wasMoved_ && mouseButton.testFlag(Qt::LeftButton)) {
            auto fromOrig = QVector3D(x, height() - y, -1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto fromEnd = QVector3D(x, height() - y, 1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto fromDir = (fromEnd - fromOrig).normalized();
            auto p = calculateIntersectionPoint(fromOrig, fromDir, 0);

            const auto tool = static_cast<GeoJsonController::Tool>(geoJsonController_->tool());
            if (tool == GeoJsonController::DrawPoint) {
                geoJsonController_->addDraftVertex(sceneToGeojson(p));
                geoJsonController_->finishDrawing();
                geoJsonHasLastLeftClick_ = false;
            } else if (tool == GeoJsonController::DrawLine || tool == GeoJsonController::DrawPolygon) {
                const QPointF clickPos(x, y);
                const bool isDoubleClick = geoJsonHasLastLeftClick_ &&
                                           geoJsonLastLeftClickTimer_.isValid() &&
                                           geoJsonLastLeftClickTimer_.elapsed() < 350 &&
                                           (QLineF(clickPos, geoJsonLastLeftClickPos_).length() < 6.0);

                geoJsonLastLeftClickPos_ = clickPos;
                geoJsonHasLastLeftClick_ = true;
                geoJsonLastLeftClickTimer_.restart();

                const int need = (tool == GeoJsonController::DrawPolygon) ? 3 : 2;
                if (isDoubleClick && geoJsonController_->draftCoords().size() >= need) {
                    geoJsonController_->finishDrawing();
                    geoJsonController_->clearPreview();
                    geoJsonHasLastLeftClick_ = false;
                } else {
                    geoJsonController_->addDraftVertex(sceneToGeojson(p));
                    geoJsonController_->clearPreview();
                }
            }

            geoJsonRenderDirty_ = true;
            QQuickFramebufferObject::update();
        }

        switchedToBottomTrackVertexComboSelectionMode_ = false;
        wasMoved_ = false;
        wasMovedMouseButton_ = Qt::MouseButton::NoButton;
        return;
    }

    if (ruler_->enabled()) {
        if (!wasMoved_ && mouseButton.testFlag(Qt::LeftButton)) {
            ruler_->onLeftClick(x, y);
        }

        switchedToBottomTrackVertexComboSelectionMode_ = false;
        wasMoved_ = false;
        wasMovedMouseButton_ = Qt::MouseButton::NoButton;
        return;
    }

    if (contactPlacementArmed_) {
        if (!wasMoved_ && mouseButton.testFlag(Qt::LeftButton)) {
            placeContactAt(x, y);
        }

        switchedToBottomTrackVertexComboSelectionMode_ = false;
        wasMoved_ = false;
        wasMovedMouseButton_ = Qt::MouseButton::NoButton;
        return;
    }

    if (!wasMoved_ && !switchedToBottomTrackVertexComboSelectionMode_ && mouseButton.testFlag(Qt::LeftButton)
        && missionRunController_->onTap(x, y)) {
        wasMovedMouseButton_ = Qt::MouseButton::NoButton;
        QQuickFramebufferObject::update();
        return;
    }

    if (switchedToBottomTrackVertexComboSelectionMode_) {
        m_mode = lastMode_;
        m_bottomTrack->mouseReleaseEvent(mouseButton, x, y);
    }

    if (!wasMoved_ && wasMovedMouseButton_ == Qt::MouseButton::NoButton) {
        m_bottomTrack->resetVertexSelection();
        boatTrack_->clearSelectedEpoch();
        m_bottomTrack->mousePressEvent(Qt::MouseButton::LeftButton, x, y);
        boatTrack_->mousePressEvent(Qt::MouseButton::LeftButton, x, y);
    }

    switchedToBottomTrackVertexComboSelectionMode_ = false;
    wasMoved_ = false;
    wasMovedMouseButton_ = Qt::MouseButton::NoButton;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::cancelPointerInteraction()
{
    //qDebug() << "GraphicsScene3dView::cancelPointerInteraction";
    clearComboSelectionRect();

    if (switchedToBottomTrackVertexComboSelectionMode_) {
        m_mode = lastMode_;
        if (m_bottomTrack) {
            m_bottomTrack->mouseReleaseEvent(Qt::MouseButton::NoButton, m_lastMousePos.x(), m_lastMousePos.y());
        }
    }

    switchedToBottomTrackVertexComboSelectionMode_ = false;
    wasMoved_ = false;
    wasMovedMouseButton_ = Qt::MouseButton::NoButton;

    if (geoJsonDragging_) {
        stopGeoJsonDrag();
        geoJsonRenderDirty_ = true;
    }

    geoJsonBlockCameraMove_ = false;
    geoJsonIgnoreNextLeftRelease_ = false;
    missionBlockCameraMove_ = false;
    missionController_->onPointerCanceled();
    ruler_->onPointerCanceled();

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::mouseWheelTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, QPointF angleDelta, Qt::Key keyboardKey)
{
    bool cameraWasMoved{ false };
    Q_UNUSED(mouseButton)

    cancelCameraPoseAnim();

    if (needToResetStartPos_) {
        m_camera->m_lookAtSave = m_camera->m_lookAt;
        m_startMousePos = QPointF(x, y);
        needToResetStartPos_ = false;
    }

    if (keyboardKey == Qt::Key_Control) {
        cancelWheelZoom();
        cancelKeyNudge();
        cancelVScaleAnim();
        float tempVerticalScale = m_verticalScale;
        angleDelta.y() > 0.0f ? tempVerticalScale += 0.3f : tempVerticalScale -= 0.3f;
        setVerticalScale(tempVerticalScale);
    }
    else if (keyboardKey == Qt::Key_Shift) {
        cancelWheelZoom();
        if (!isNorth_ && !missionEditorActive_) {
            angleDelta.y() > 0.0f ? shiftCameraZAxis(5) : shiftCameraZAxis(-5);
            cameraWasMoved = true;
        }
    }
    else {
        const qreal wheelStepsRaw = angleDelta.y() / kWheelDeltaUnit;
        const qreal wheelSteps = qBound(-kWheelMaxSteps, wheelStepsRaw, kWheelMaxSteps);
        if (std::fabs(wheelSteps) > 1e-6) {
            queueWheelZoom(wheelSteps, QPointF(x, y));
        }
    }

    updatePlaneGrid();
    QQuickFramebufferObject::update();

    if (cameraWasMoved) {
        onCameraMoved();
    }
}

void GraphicsScene3dView::pinchTrigger(const QPointF& prevCenter, const QPointF& currCenter, qreal scaleDelta, qreal angleDelta)
{
    cancelCameraPoseAnim();
    cancelWheelZoom();
    cancelKeyNudge();

    const qreal dx = currCenter.x() - prevCenter.x();
    const qreal dy = currCenter.y() - prevCenter.y();
    const qreal centerShiftLen = QLineF(prevCenter, currCenter).length();
    const qreal absScale = std::fabs(scaleDelta);
    const qreal absAngle = std::fabs(angleDelta);

    const bool gestureRestart = !pinchGestureTimer_.isValid() || pinchGestureTimer_.elapsed() > 170;
    if (gestureRestart) {
        pinchPanZoomWeight_ = 1.0;
        pinchTiltWeight_ = 0.0;
        pinchRotateWeight_ = 0.0;
        pinchPanAccumPx_ = QPointF();
        pinchTiltAccumPx_ = 0.0;
        pinchRotateAccumDeg_ = 0.0;
    }

    const bool canRotate = !isNorth_ && m_camera->getIsPerspective();
    const bool canTilt = canRotate && !missionEditorActive_;
    const bool canRotateOrTilt = canRotate || canTilt;
    const qreal absDx = std::fabs(dx);
    const qreal absDy = std::fabs(dy);

    const qreal normScale = qBound<qreal>(0.0, absScale / 0.10, 1.0);
    const qreal normShift = qBound<qreal>(0.0, centerShiftLen / 12.0, 1.0);
    const qreal normAngle = qBound<qreal>(0.0, absAngle / 2.8, 1.0);
    const qreal normDy = qBound<qreal>(0.0, absDy / 8.0, 1.0);
    const qreal verticalDominance = qBound<qreal>(0.0, (absDy - absDx * 0.8) / 7.0, 1.0);

    qreal tiltEvidence = 0.0;
    qreal rotateEvidence = 0.0;
    if (canTilt) {
        tiltEvidence = normDy * verticalDominance * (1.0 - normScale) * (1.0 - normAngle);
    }
    if (canRotate) {
        rotateEvidence = normAngle * (1.0 - normScale * 0.5);
    }

    qreal panZoomEvidence = qMax(normScale, normShift);
    panZoomEvidence *= (1.0 - qMax(tiltEvidence, rotateEvidence) * 0.55);
    panZoomEvidence = qBound<qreal>(0.0, panZoomEvidence, 1.0);

    const qreal blend = gestureRestart ? 1.0 : 0.35;
    pinchPanZoomWeight_ = pinchPanZoomWeight_ * (1.0 - blend) + panZoomEvidence * blend;
    pinchTiltWeight_ = pinchTiltWeight_ * (1.0 - blend) + tiltEvidence * blend;
    pinchRotateWeight_ = pinchRotateWeight_ * (1.0 - blend) + rotateEvidence * blend;

    if (!canRotateOrTilt) {
        pinchPanZoomWeight_ = 1.0;
        pinchTiltWeight_ = 0.0;
        pinchRotateWeight_ = 0.0;
    }

    qreal sumWeights = pinchPanZoomWeight_ + pinchTiltWeight_ + pinchRotateWeight_;
    if (sumWeights < 1e-6) {
        pinchPanZoomWeight_ = 1.0;
        pinchTiltWeight_ = 0.0;
        pinchRotateWeight_ = 0.0;
        sumWeights = 1.0;
    }

    qreal panWeight = pinchPanZoomWeight_ / sumWeights;
    qreal tiltWeight = pinchTiltWeight_ / sumWeights;
    qreal rotateWeight = pinchRotateWeight_ / sumWeights;

    if (tiltWeight > 0.45 || rotateWeight > 0.45) {
        panWeight *= 0.2;
    }
    panWeight = qBound<qreal>(0.0, panWeight, 1.0);

    if (centerShiftLen > 0.25 && panWeight > 0.02) {
        QVector3D fromPoint;
        QVector3D toPoint;
        const bool hasFrom = tryProjectScreenToPlane(prevCenter.x(), prevCenter.y(), 0.0f, fromPoint);
        const bool hasTo = tryProjectScreenToPlane(currCenter.x(), currCenter.y(), 0.0f, toPoint);
        if (hasFrom && hasTo) {
            const QVector2D fromVec(fromPoint.x(), fromPoint.y());
            const QVector2D toVec(toPoint.x(), toPoint.y());
            const QVector2D blendedTo = fromVec + (toVec - fromVec) * static_cast<float>(panWeight);
            m_camera->m_lookAtSave = m_camera->m_lookAt;
            m_camera->move(fromVec, blendedTo);
            pinchPanAccumPx_ += QPointF(dx, dy) * panWeight;
        }
    }

    const qreal zoomWeight = qBound<qreal>(0.0, 1.0 - tiltWeight * 0.65, 1.0);
    const qreal pinchStepsRaw = scaleDelta * kPinchScaleToSteps * zoomWeight;
    const qreal pinchSteps = qBound(-kPinchMaxSteps, pinchStepsRaw, kPinchMaxSteps);
    if (std::fabs(pinchSteps) > 1e-6) {
        zoomAroundScreenAnchor(pinchSteps, currCenter);
    }

    bool updateAxesRotation = false;
    if (canTilt && tiltWeight > 0.08 && absDy > 0.2) {
        const QPointF tiltCenter(currCenter.x(), prevCenter.y() + dy * tiltWeight * kPinchTiltSpeedBoost);
        m_camera->rotate(prevCenter, tiltCenter, 0.0, height());
        pinchTiltAccumPx_ += dy * tiltWeight;
        updateAxesRotation = true;
    }
    if (canRotate && rotateWeight > 0.08 && absAngle > 0.05) {
        m_camera->rotate(currCenter, currCenter, -angleDelta * rotateWeight, height());
        pinchRotateAccumDeg_ += angleDelta * rotateWeight;
        updateAxesRotation = true;
    }
    if (updateAxesRotation) {
        m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
    }

    if (std::hypot(pinchPanAccumPx_.x(), pinchPanAccumPx_.y()) > mouseThreshold_
        || std::fabs(pinchTiltAccumPx_) > mouseThreshold_
        || std::fabs(pinchRotateAccumDeg_) > kPinchPauseRotateDeg) {
        notifyManualCameraInteraction();
    }

    pinchGestureTimer_.restart();

    updatePlaneGrid();
    QQuickFramebufferObject::update();

    onCameraMoved();
}

bool GraphicsScene3dView::keyPressTrigger(Qt::Key key)
{
    if (missionEditorActive_ && missionController_->onKey(key)) {
        QQuickFramebufferObject::update();
        return true;
    }

    if (geoJsonEnabled_) {
        if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
            geojsonDeleteSelectedFeature();
            return true;
        }
        if (key == Qt::Key_Escape) {
            geojsonCancelDrawing();
            return true;
        }
    }

    if (ruler_->onKey(key)) {
        return true;
    }

    const bool handled = m_bottomTrack->keyPressEvent(key);

    QQuickFramebufferObject::update();

    return handled;
}

void GraphicsScene3dView::zoomStepTrigger(qreal delta)
{
    if (!m_camera || !std::isfinite(delta) || std::fabs(delta) <= 1e-6) {
        return;
    }

    cancelCameraPoseAnim();
    queueWheelZoom(delta * 0.3, QPointF(width() * 0.5, height() * 0.5));
}
void GraphicsScene3dView::panStepTrigger(qreal dx, qreal dy)
{
    if (!m_camera || !std::isfinite(dx) || !std::isfinite(dy)) {
        return;
    }

    cancelCameraPoseAnim();

    if (keyPanResidual_.x() * dx < 0.0) {
        keyPanResidual_.setX(0.0);
    }
    if (keyPanResidual_.y() * dy < 0.0) {
        keyPanResidual_.setY(0.0);
    }
    if (qFuzzyIsNull(keyPanResidual_.x())) {
        keyPanXSmoother_.reset();
    }
    if (qFuzzyIsNull(keyPanResidual_.y())) {
        keyPanYSmoother_.reset();
    }
    keyPanResidual_ += QPointF(dx, dy);

    notifyManualCameraInteraction();
    if (!keyNudgeTimer_->isActive()) {
        keyNudgeTimer_->start();
    }
}
void GraphicsScene3dView::zStepTrigger(qreal delta)
{
    if (!std::isfinite(delta) || std::fabs(delta) <= 1e-6) {
        return;
    }

    cancelVScaleAnim();

    const qreal step = delta * 0.3;
    if (keyVScaleResidual_ * step < 0.0) {
        keyVScaleResidual_ = 0.0;
    }
    if (qFuzzyIsNull(keyVScaleResidual_)) {
        keyVScaleSmoother_.reset();
    }
    keyVScaleResidual_ += step;

    if (!keyNudgeTimer_->isActive()) {
        keyNudgeTimer_->start();
    }
}
void GraphicsScene3dView::resetCameraAngleTrigger()
{
    if (!m_camera || !m_axesThumbnailCamera) {
        return;
    }

    cancelKeyNudge();

    m_camera->resetRotationAngle();
    m_axesThumbnailCamera->resetRotationAngle();
    updatePlaneGrid();
    QQuickFramebufferObject::update();
    onCameraMoved();
}

void GraphicsScene3dView::forceRefresh()
{
    forceUpdateDatasetLlaRef();
    dataZoomIndx_ = -1;
    updateProjection();
    onCameraMoved();
    QQuickFramebufferObject::update();
}

QObject* GraphicsScene3dView::ruler() const
{
    return ruler_;
}

void GraphicsScene3dView::setRulerEnabled(bool enabled)
{
    ruler_->setEnabled(enabled);
}

void GraphicsScene3dView::setContactPlacementArmed(bool armed)
{
    if (contactPlacementArmed_ == armed) {
        return;
    }

    contactPlacementArmed_ = armed;
    if (!armed && contacts_) {
        contacts_->cancelPlacement();
    }

    if (armed) {
        holdFollowForContact();
    }
    else {
        releaseFollowAfterContact();
    }

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::holdFollowForContact()
{
    if (!trackLastData_) {
        return;
    }

    const bool wasPending = followReturnPending();

    animator_.cancel(ChFollow);
    stopFollowTick();
    followResumeTimer_->stop();
    followTickTimer_->stop();

    followSuspended_ = true;
    contactFollowPending_ = true;
    if (wasPending) {
        emit followReturnStateChanged();
    }
}

void GraphicsScene3dView::releaseFollowAfterContact()
{
    if (!contactFollowPending_) {
        return;
    }

    if (!followSuspended_ || !trackLastData_) {
        contactFollowPending_ = false;
        return;
    }

    if (!positionsLive_) {
        return;
    }

    contactFollowPending_ = false;
    followResumeTimer_->start();
    if (!followTickTimer_->isActive()) {
        followTickTimer_->start();
    }
    emit followReturnStateChanged();
}

bool GraphicsScene3dView::placeContactAt(qreal x, qreal y)
{
    if (!contacts_ || !datasetPtr_ || !m_camera) {
        return false;
    }

    const QRect viewport = boundingRect().toRect();
    const auto rayOrig = QVector3D(x, height() - y, -1.0f).unproject(m_camera->m_view * m_model, m_projection, viewport);
    const auto rayEnd = QVector3D(x, height() - y, 1.0f).unproject(m_camera->m_view * m_model, m_projection, viewport);
    Ray ray;
    ray.setOrigin(rayOrig);
    ray.setDirection((rayEnd - rayOrig).normalized());

    int epochIndx = -1;
    float depth = 0.0f;
    QVector3D fallback;
    bool haveFallback = false;

    if (m_bottomTrack && !m_bottomTrack->cdata().isEmpty()) {
        const auto hits = ray.hitObject(m_bottomTrack, Ray::HittingMode::Vertex);
        if (!hits.isEmpty()) {
            epochIndx = m_bottomTrack->vertex2Epoch_.value(hits.first().indices().first, -1);
            fallback = hits.first().worldIntersection();
            haveFallback = true;
            if (std::isfinite(fallback.z()) && fallback.z() < 0.0f) {
                depth = -fallback.z();
            }
        }
    }

    if (epochIndx < 0 && boatTrack_ && !boatTrack_->cdata().isEmpty()) {
        const auto hits = ray.hitObject(boatTrack_, Ray::HittingMode::Vertex);
        if (!hits.isEmpty()) {
            epochIndx = hits.first().indices().first;
            fallback = hits.first().worldIntersection();
            haveFallback = true;
        }
    }

    auto* epoch = datasetPtr_->fromIndex(epochIndx);
    if (!epoch) {
        return false;
    }

    if (depth <= 0.0f) {
        const double bottomDepth = epoch->distProccesing();
        depth = std::isfinite(bottomDepth) ? static_cast<float>(bottomDepth) : 0.0f;
    }

    QVector3D ned;
    if (!tryProjectScreenToPlane(x, y, -depth, ned)) {
        if (!haveFallback) {
            return false;
        }
        ned = fallback;
    }
    ned.setZ(-depth);

    const GeoJsonCoord geo = sceneToGeojson(ned);
    contacts_->beginPlacement(epochIndx, ned, depth, geo.lat, geo.lon, x, y);
    QQuickFramebufferObject::update();

    return true;
}

void GraphicsScene3dView::setGeoJsonEnabled(bool enabled)
{
    if (geoJsonEnabled_ == enabled) {
        return;
    }

    geoJsonEnabled_ = enabled;
    geoJsonController_->setEnabled(geoJsonEnabled_);
    geoJsonLayer_->setVisible(geoJsonEnabled_);

    if (!geoJsonEnabled_) {
        stopGeoJsonDrag();
        geoJsonController_->cancelDrawing();
        geoJsonHasLastLeftClick_ = false;
    }

    geoJsonRenderDirty_ = true;
    rebuildGeoJsonLayerIfNeeded();
    emit geoJsonEnabledChanged();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::geojsonFinishDrawing()
{
    geoJsonController_->finishDrawing();
    geoJsonRenderDirty_ = true;
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::geojsonFinishDrawingDoubleClick()
{
    geoJsonIgnoreNextLeftRelease_ = true;
    geojsonFinishDrawing();
}

void GraphicsScene3dView::geojsonCancelDrawing()
{
    geoJsonController_->cancelDrawing();
    geoJsonRenderDirty_ = true;
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::geojsonUndoLastVertex()
{
    geoJsonController_->undoLastVertex();
    geoJsonRenderDirty_ = true;
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::geojsonDeleteSelectedFeature()
{
    geoJsonController_->deleteSelectedFeature();
    geoJsonRenderDirty_ = true;
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::geojsonFitInView()
{
    if (!geoJsonEnabled_) {
        return;
    }

    if (!geoJsonBounds_.isValid() || geoJsonBounds_.isEmpty()) {
        qDebug() << "[GeoJSON] fitInView skipped: bounds invalid/empty";
        return;
    }

    const float maxSize = std::max(geoJsonBounds_.width(),
                                   std::max(geoJsonBounds_.height(), geoJsonBounds_.length()));
    if (!(maxSize > 0.0f) || !std::isfinite(maxSize)) {
        qDebug() << "[GeoJSON] fitInView skipped: maxSize invalid" << maxSize;
        return;
    }

    const float fov = static_cast<float>(m_camera->fov());
    const float halfFovRad = qDegreesToRadians(fov * 0.5f);
    const float tanHalf = std::tan(halfFovRad);
    if (!(tanHalf > 0.0f) || !std::isfinite(tanHalf)) {
        return;
    }

    const float d = (maxSize * 0.5f) / tanHalf * 2.0f;
    if (d > 0.0f && std::isfinite(d)) {
        m_camera->setDistance(d);
    }
    m_camera->focusOnPosition(geoJsonBounds_.center());

    updatePlaneGrid();
    updateProjection();
    QQuickFramebufferObject::update();

    rebuildGeoJsonLayerIfNeeded();

    qDebug() << "[GeoJSON] fitInView: center" << geoJsonBounds_.center() << "dist" << d;
}

void GraphicsScene3dView::bottomTrackActionEvent(BottomTrack::ActionEvent actionEvent)
{
    m_bottomTrack->actionEvent(actionEvent);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setTrackLastData(bool state)
{
    trackLastData_ = state;

    if (!state) {
        cancelFollowReturn();
    }
}

void GraphicsScene3dView::flyToLastPosition()
{
    if (!trackLastData_ || missionEditorActive_) {
        return;
    }

    followSuspended_ = true;
    beginFollowReturn();
}

void GraphicsScene3dView::setTextureIdByTileIndx(const map::TileIndex &tileIndx, GLuint textureId)
{
    emit sendMapTextureIdByTileIndx(tileIndx, textureId);
}

void GraphicsScene3dView::setGridVisibility(bool state)
{
    gridVisibility_ = state;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setUseAngleLocation(bool state)
{
    useAngleLocation_ = state;
}

void GraphicsScene3dView::setNavigatorViewLocation(bool state)
{
    navigatorViewLocation_ = state;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setSmoothFollow(bool state)
{
    if (smoothFollow_ == state) {
        return;
    }

    smoothFollow_ = state;
    if (!smoothFollow_) {
        stopFollowTick();
    }
}

void GraphicsScene3dView::setCompassState(bool state)
{
    compass_ = state;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setCompassPos(int val)
{
    compassPos_ = val;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setCompassSize(int val)
{
    compassSize_ = val;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setScaleBarState(bool state)
{
    scaleBar_ = state;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setUsblLayerVisible(bool state)
{
    // Through the controller rather than straight at the layer: it owns the history, and hiding
    // the layer must not be a reason to forget where a beacon has been.
    if (usblLayerController_) {
        usblLayerController_->setEnabled(state);
    }

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setUsblBeaconTrackDots(bool state)
{
    if (usblLayer_) {
        usblLayer_->setBeaconTrackStyle(state ? UsblLayer::TrackStyle::Dots
                                              : UsblLayer::TrackStyle::Line);
    }

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setUsblHeadTrackDots(bool state)
{
    if (usblLayer_) {
        usblLayer_->setHeadTrackStyle(state ? UsblLayer::TrackStyle::Dots
                                            : UsblLayer::TrackStyle::Line);
    }

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::resetHeadingToNorth()
{
    if (!m_camera) {
        return;
    }

    const QVector2D startMain = m_camera->getRotAngle();
    const float startMainX = startMain.x();
    const float startMainY = startMain.y();
    const float twoPi      = 2.0f * static_cast<float>(M_PI);
    const float targetMainX = twoPi * std::round(startMainX / twoPi); // nearest north, shortest-path heading

    float startThumbX = startMainX;
    float startThumbY = startMainY;
    if (m_axesThumbnailCamera) {
        const QVector2D s = m_axesThumbnailCamera->getRotAngle();
        startThumbX = s.x();
        startThumbY = s.y();
    }
    const float targetThumbX = twoPi * std::round(startThumbX / twoPi);

    if (std::fabs(targetMainX - startMainX) < 1e-4f && std::fabs(startMainY) < 1e-4f) {
        animator_.cancel(ChHeading);
        return; // already north + perpendicular to ground
    }

    animator_.start(ChHeading, anim::Heading,
                    [this, startMainX, targetMainX, startMainY, startThumbX, targetThumbX, startThumbY](qreal value) -> void {
        const float t = static_cast<float>(value);
        if (m_camera) {
            m_camera->setRotAngle(QVector2D(startMainX + (targetMainX - startMainX) * t,
                                            startMainY * (1.0f - t)));
        }
        if (m_axesThumbnailCamera) {
            m_axesThumbnailCamera->setRotAngle(QVector2D(startThumbX + (targetThumbX - startThumbX) * t,
                                                         startThumbY * (1.0f - t)));
        }
        QQuickFramebufferObject::update();
    },
                    [this]() -> void {
        if (m_camera) {
            m_camera->setRotAngle(QVector2D(0.0f, 0.0f));
        }
        if (m_axesThumbnailCamera) {
            m_axesThumbnailCamera->setRotAngle(QVector2D(0.0f, 0.0f));
        }
        QQuickFramebufferObject::update();
        onCameraMoved();
    });
}

bool GraphicsScene3dView::followReturnPending() const
{
    return followSuspended_ && positionsLive_ && followResumeTimer_ && followResumeTimer_->isActive();
}

int GraphicsScene3dView::followReturnRemainingMs() const
{
    return followReturnPending() ? followResumeTimer_->remainingTime() : 0;
}

double GraphicsScene3dView::followReturnDeadlineMs() const
{
    return followReturnPending()
        ? static_cast<double>(QDateTime::currentMSecsSinceEpoch() + followResumeTimer_->remainingTime())
        : 0.0;
}

int GraphicsScene3dView::followReturnSeconds() const
{
    if (!followReturnPending()) {
        return 0;
    }
    return static_cast<int>(std::ceil(followResumeTimer_->remainingTime() / 1000.0));
}

void GraphicsScene3dView::returnToBoatNow()
{
    if (!followSuspended_) {
        return;
    }
    followResumeTimer_->stop();
    beginFollowReturn();
}

void GraphicsScene3dView::notifyManualCameraInteraction()
{
    stopFollowTick();

    if (!trackLastData_ || !positionsLive_ || missionEditorActive_) {
        return;
    }

    animator_.cancel(ChFollow);

    followSuspended_ = true;
    if (contactPlacementArmed_) {
        return;
    }
    followResumeTimer_->start();
    if (!followTickTimer_->isActive()) {
        followTickTimer_->start();
    }

    emit followReturnStateChanged();
}

void GraphicsScene3dView::beginFollowReturn()
{
    if (!followSuspended_ || !trackLastData_ || missionEditorActive_) {
        return;
    }

    followTickTimer_->stop();

    animator_.cancel(ChFollow);
    stopFollowTick();

    if (!m_camera || !datasetPtr_ || !datasetPtr_->isValidBoatCoordinate()) { // no valid boat fix — nothing to fly to
        followSuspended_ = false;
        emit followReturnStateChanged();
        return;
    }

    // Roamed far -> view frame diverged from the dataset frame; realign so the
    // boat coordinates are reachable (otherwise the camera never reaches data).
    if (m_camera->viewLlaRef_ != m_camera->datasetLlaRef_) {
        forceUpdateDatasetLlaRef();
    }

    followReturnStartLookAt_ = m_camera->m_lookAt;
    const float startDist = static_cast<float>(m_camera->m_distToFocusPoint);
    const QVector2D startRot = m_camera->getRotAngle();

    // Keep the user's zoom, but descend when zoomed out past the dataset, and
    // stay inside the perspective range so per-position follow can run (handles
    // returning from the ortho map view too).
    const float maxSize = std::max(m_bounds.width(), std::max(m_bounds.height(), m_bounds.length()));
    const float fitDist = (maxSize / 2.0f) / std::tan(m_camera->fov() / 2.0f) * 2.0f;
    float targetDist = startDist;
    if (fitDist > 0.0f && targetDist > fitDist) {
        targetDist = fitDist;
    }
    targetDist = std::min(targetDist, perspectiveEdge_ * 0.9f);

    const float targetRotX = startRot.x();
    const float targetRotY = navigatorViewLocation_ ? qDegreesToRadians(kMaxPitchDeg) : startRot.y();

    emit followReturnStateChanged();

    animator_.start(ChFollow, anim::Follow,
                    [this, startRot, targetRotX, targetRotY, startDist, targetDist](qreal value) -> void {
        if (!m_camera || !datasetPtr_ || !datasetPtr_->isValidBoatCoordinate()) {
            return;
        }
        const LLA boatLla(datasetPtr_->getBoatLatitude(), datasetPtr_->getBoatLongitude(), 0.0);
        const NED ned(&boatLla, &m_camera->viewLlaRef_, m_camera->getIsPerspective());
        if (!ned.isCoordinatesValid()) {
            return;
        }
        QVector3D target(ned.n, ned.e, 1.0f);

        if (navigatorViewLocation_) {
            target += navigatorLeadOffset();
        }

        const float t = static_cast<float>(value);
        const float dist = startDist + (targetDist - startDist) * t;
        const float rotX = startRot.x() + (targetRotX - startRot.x()) * t;
        const float rotY = startRot.y() + (targetRotY - startRot.y()) * t;
        const QVector3D blended = followReturnStartLookAt_ * (1.0f - t) + target * t;

        m_camera->setDistance(dist);
        m_camera->setRotAngle(QVector2D(rotX, rotY));
        m_camera->focusOnPosition(blended);
        if (m_axesThumbnailCamera) {
            m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
        }
        updateProjection();
        updatePlaneGrid();
        QQuickFramebufferObject::update();
        onCameraMoved();
    },
                    [this]() -> void {
        followSuspended_ = false;
        if (m_camera) {
            m_camera->yawSmoother_.reset();
            m_camera->pitchSmoother_.reset();
        }
        emit followReturnStateChanged();
    });
}

void GraphicsScene3dView::cancelFollowReturn()
{
    if (followResumeTimer_) {
        followResumeTimer_->stop();
    }
    if (followTickTimer_) {
        followTickTimer_->stop();
    }
    animator_.cancel(ChFollow);
    stopFollowTick();

    contactFollowPending_ = false;
    const bool wasSuspended = followSuspended_;
    followSuspended_ = false;
    if (wasSuspended) {
        emit followReturnStateChanged();
    }
}

void GraphicsScene3dView::descendToFirstFix()
{
    if (!m_camera || !datasetPtr_ || missionEditorActive_ || m_camera->getIsPerspective()
        || datasetPtr_->getState() != Dataset::DatasetState::kConnection) {
        return;
    }

    cancelWheelZoom();

    const float startDist = m_camera->m_distToFocusPoint;

    animator_.start(ChPose, anim::Follow,
                    [this, startDist](qreal value) -> void {
        if (!m_camera) {
            return;
        }
        m_camera->setDistance(startDist * std::pow(firstFixCameraHeight_ / startDist, static_cast<float>(value)));
        updateProjection();
        updatePlaneGrid();
        QQuickFramebufferObject::update();
        onCameraMoved();
    });
}

void GraphicsScene3dView::applyShadowSettingsToSceneRenderObjects()
{
    auto applyFor = [this](SceneObject::RenderImplementation* impl) {
        if (!impl) {
            return;
        }
        impl->setShadowSettings(shadowsEnabled_, shadowVector_, shadowAmbient_, shadowIntensity_, shadowHighlight_);
    };

    applyFor(dynamic_cast<CoordinateAxes::CoordinateAxesRenderImplementation*>(m_coordAxes->m_renderImpl));
    applyFor(dynamic_cast<SurfaceView::SurfaceViewRenderImplementation*>(surfaceView_->m_renderImpl));
    applyFor(dynamic_cast<NavigationArrow::NavigationArrowRenderImplementation*>(navigationArrow_->m_renderImpl));
}

void GraphicsScene3dView::setShadowsEnabled(bool state)
{
    if (shadowsEnabled_ == state) {
        return;
    }

    shadowsEnabled_ = state;
    applyShadowSettingsToSceneRenderObjects();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setShadowVectorX(float value)
{
    if (!std::isfinite(value)) {
        return;
    }
    if (qFuzzyCompare(shadowVector_.x() + 1.0f, value + 1.0f)) {
        return;
    }

    shadowVector_.setX(value);
    applyShadowSettingsToSceneRenderObjects();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setShadowVectorY(float value)
{
    if (!std::isfinite(value)) {
        return;
    }
    if (qFuzzyCompare(shadowVector_.y() + 1.0f, value + 1.0f)) {
        return;
    }

    shadowVector_.setY(value);
    applyShadowSettingsToSceneRenderObjects();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setShadowVectorZ(float value)
{
    if (!std::isfinite(value)) {
        return;
    }
    if (qFuzzyCompare(shadowVector_.z() + 1.0f, value + 1.0f)) {
        return;
    }

    shadowVector_.setZ(value);
    applyShadowSettingsToSceneRenderObjects();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setShadowIntensity(float value)
{
    Q_UNUSED(value);
    constexpr float kFixedShadowIntensity = 1.0f;
    if (qFuzzyCompare(shadowIntensity_ + 1.0f, kFixedShadowIntensity + 1.0f)) {
        return;
    }

    shadowIntensity_ = kFixedShadowIntensity;
    applyShadowSettingsToSceneRenderObjects();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setShadowAmbient(float value)
{
    const float clamped = clampShadowFactor(value, shadowAmbient_);
    if (qFuzzyCompare(shadowAmbient_ + 1.0f, clamped + 1.0f)) {
        return;
    }

    shadowAmbient_ = clamped;
    applyShadowSettingsToSceneRenderObjects();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setShadowHighlight(float value)
{
    const float clamped = clampShadowFactor(value, shadowHighlight_);
    if (qFuzzyCompare(shadowHighlight_ + 1.0f, clamped + 1.0f)) {
        return;
    }

    shadowHighlight_ = clamped;
    applyShadowSettingsToSceneRenderObjects();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setPlaneGridType(bool def)
{
    planeGridType_ = def;

    m_planeGrid.get()->setType(def);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setPlaneGridCircleSize(int val)
{
    m_planeGrid->setCircleSize(val);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setPlaneGridCircleStep(int val)
{
    m_planeGrid->setCircleStep(val);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setPlaneGridCircleAngle(int val)
{
    m_planeGrid->setCircleAngle(val);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setPlaneGridCircleLabels(bool state)
{
    m_planeGrid->setCircleLabels(state);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setForceSingleZoomEnabled(bool state)
{
    if (forceSingleZoomEnabled_ == state) {
        return;
    }

    forceSingleZoomEnabled_ = state;
    if (forceSingleZoomEnabled_) {
        forceSingleZoomSnapPending_ = true;
    }
    onCameraMoved();
}

void GraphicsScene3dView::setForceSingleZoomValue(int zoom)
{
    if (zoom <= 0 || forceSingleZoomValue_ == zoom) {
        return;
    }

    forceSingleZoomValue_ = zoom;
    forceSingleZoomSnapPending_ = true;
    onCameraMoved();
}

void GraphicsScene3dView::setSyncLoupeVisible(bool state)
{
    if (syncLoupeVisible_ == state) {
        return;
    }

    syncLoupeVisible_ = state;
    refreshSyncLoupePreview();
    emit syncLoupeStateChanged();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setSyncLoupeUiAllowed(bool allowed)
{
    if (syncLoupeUiAllowed_ == allowed) {
        return;
    }

    syncLoupeUiAllowed_ = allowed;
    refreshSyncLoupePreview();
    emit syncLoupeStateChanged();

    if (syncLoupeUiAllowed_) {
        QQuickFramebufferObject::update();
    }
}

void GraphicsScene3dView::setSyncLoupeSize(int val)
{
    const int bounded = qBound(1, val, 3);
    if (syncLoupeSize_ == bounded) {
        return;
    }

    syncLoupeSize_ = bounded;
    refreshSyncLoupePreview();
    emit syncLoupeStateChanged();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setSyncLoupeZoom(int val)
{
    const int bounded = qBound(0, val, 300);
    if (syncLoupeZoom_ == bounded) {
        return;
    }

    syncLoupeZoom_ = bounded;
    refreshSyncLoupePreview();
    emit syncLoupeStateChanged();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setSyncLoupeZoomAdjusting(bool adjusting)
{
    if (syncLoupeZoomAdjusting_ == adjusting) {
        return;
    }

    syncLoupeZoomAdjusting_ = adjusting;
    refreshSyncLoupePreview();
    emit syncLoupeStateChanged();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setSyncEpochIndex(int epochIndex)
{
    if (syncEpochIndex_ == epochIndex) {
        return;
    }

    syncEpochIndex_ = epochIndex;

    if (usblLayerController_) {
        usblLayerController_->setSyncEpochIndex(syncEpochIndex_);
    }

    emit syncEpochIndexChanged();

    if (!syncLoupeUiAllowed_ && !syncLoupeZoomAdjusting_) {
        return;
    }

    refreshSyncLoupePreview();
    emit syncLoupeStateChanged();
}

int GraphicsScene3dView::syncEpochIndex() const
{
    return syncEpochIndex_;
}

void GraphicsScene3dView::clearEpochSync()
{
    if (m_bottomTrack) {
        m_bottomTrack->clearVertexHighlight();
    }

    if (boatTrack_) {
        boatTrack_->clearSelectedEpoch();
    }
    else {
        setSyncEpochIndex(-1);
    }

    core.clearEpochCursors();
    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setEpochSyncEnabled(bool state)
{
    if (epochSyncEnabled_ == state) {
        return;
    }

    epochSyncEnabled_ = state;

    if (!epochSyncEnabled_) {
        m_bottomTrack->resetVertexSelection();
        boatTrack_->clearSelectedEpoch();
        setSyncEpochIndex(-1);
        QQuickFramebufferObject::update();
    }
}

void GraphicsScene3dView::updateForceSingleZoomAutoState()
{
    if (!core.getNeedForceZooming()) {
        const bool wasActive = forceSingleZoomAutoActive_;
        forceSingleZoomAutoActive_ = false;
        forceSingleZoomEnabled_ = false;
        forceSingleZoomSnapPending_ = false;
        forceSingleZoomWasActive_ = false;
        if (wasActive) {
            emit forceSingleZoomAutoStateChanged(false);
        }
        return;
    }
    const bool active = datasetState_ == static_cast<int>(Dataset::DatasetState::kConnection);
    if (forceSingleZoomAutoActive_ == active) {
        return;
    }

    forceSingleZoomAutoActive_ = active;
    if (forceSingleZoomAutoActive_) {
        forceSingleZoomEnabled_ = true;
        forceSingleZoomValue_ = 5;
        forceSingleZoomSnapPending_ = true;
    }
    else {
        forceSingleZoomEnabled_ = false;
    }

    emit forceSingleZoomAutoStateChanged(forceSingleZoomAutoActive_);
}

void GraphicsScene3dView::setActiveZeroing(bool state)
{
    m_planeGrid->setActiveZeroing(state);
}

void GraphicsScene3dView::refreshSyncLoupePreview()
{
    bool overlayVisible = false;
    float depthFrom = 0.0f;
    float depthTo = 0.0f;
    float centerDepth = 0.0f;
    bool flipY = false;

    const bool loupeUiEffective = syncLoupeUiAllowed_ || syncLoupeZoomAdjusting_;
    if (syncLoupeVisible_ && loupeUiEffective && datasetPtr_ && syncEpochIndex_ >= 0) {
        const int datasetSize = datasetPtr_->size();
        if (syncEpochIndex_ < datasetSize) {
            if (auto* epoch = datasetPtr_->fromIndex(syncEpochIndex_); epoch) {
                ChannelId firstChannelId = channelNone();
                uint8_t firstSubChannelId = 0;
                ChannelId secondChannelId = channelNone();
                uint8_t secondSubChannelId = 0;
                bool hasSecondChannel = false;
                if (const auto channels = datasetPtr_->channelsList(); !channels.isEmpty()) {
                    firstChannelId = channels.first().channelId_;
                    firstSubChannelId = channels.first().subChannelId_;
                    hasSecondChannel = channels.size() > 1;
                    if (hasSecondChannel) {
                        secondChannelId = channels.at(1).channelId_;
                        secondSubChannelId = channels.at(1).subChannelId_;
                    }
                }
                flipY = false;

                float rangeFrom = NAN;
                float rangeTo = NAN;
                if (firstChannelId.isValid()) {
                    datasetPtr_->getMaxDistanceRange(&rangeFrom, &rangeTo, firstChannelId, firstSubChannelId, secondChannelId, secondSubChannelId);
                }
                if (!std::isfinite(rangeFrom) || !std::isfinite(rangeTo) || rangeTo <= rangeFrom) {
                    float maxRange = epoch->getMaxRange(firstChannelId);
                    if (!std::isfinite(maxRange) || maxRange <= 0.0f) {
                        maxRange = epoch->getMaxRange();
                    }
                    if (!std::isfinite(maxRange) || maxRange <= 0.0f) {
                        maxRange = 20.0f;
                    }
                    rangeFrom = 0.0f;
                    rangeTo = maxRange;
                }

                bool hasBottomDepth = false;
                if (firstChannelId.isValid()) {
                    const float btDepth = static_cast<float>(epoch->distProccesing(firstChannelId));
                    if (std::isfinite(btDepth)) {
                        centerDepth = std::abs(btDepth);
                        hasBottomDepth = true;
                    }
                }

                depthFrom = rangeFrom;
                depthTo = rangeTo;
                if (!hasBottomDepth) {
                    centerDepth = hasSecondChannel ? NAN : 0.0f;
                }

                const float minDepth = qMin(depthFrom, depthTo);
                const float maxDepth = qMax(depthFrom, depthTo);
                if (std::isfinite(centerDepth)) {
                    centerDepth = qBound(minDepth, centerDepth, maxDepth);
                }
                overlayVisible = maxDepth > minDepth;
            }
        }
    }

    auto sameFloat = [](float a, float b) {
        if (std::isnan(a) && std::isnan(b)) {
            return true;
        }
        return qFuzzyCompare(a + 1.0f, b + 1.0f);
    };
    const bool changed = syncLoupeOverlayVisible_ != overlayVisible ||
                         !sameFloat(syncLoupeDepthFrom_, depthFrom) ||
                         !sameFloat(syncLoupeDepthTo_, depthTo) ||
                         !sameFloat(syncLoupeCenterDepth_, centerDepth) ||
                         syncLoupeFlipY_ != flipY;

    syncLoupeOverlayVisible_ = overlayVisible;
    syncLoupeDepthFrom_ = depthFrom;
    syncLoupeDepthTo_ = depthTo;
    syncLoupeCenterDepth_ = centerDepth;
    syncLoupeFlipY_ = flipY;

    if (changed) {
        emit syncLoupeStateChanged();
    }
}

void GraphicsScene3dView::updateProjection()
{
    QMatrix4x4 currProj;

    if (m_camera) {
        if (m_camera->getIsPerspective()) {
            float coeff = m_camera->getHeightAboveGround() / perspectiveEdge_;
            qreal fixFov = m_camera->fov() + m_camera->fov() * coeff;
            currProj.perspective(fixFov, static_cast<float>(width() / height()), nearPlanePersp_, farPlanePersp_);
        }
        else {
            float orthV = m_camera->getHeightAboveGround();
            float aspectRatio = width() / height();
            currProj.ortho(-orthV * aspectRatio, orthV * aspectRatio, -orthV, orthV, orthV * nearPlaneOrthoCoeff_, orthV * farPlaneOrthoCoeff_);
        }

        const QPointF shift = missionProjectionShift();
        if (!shift.isNull()) {
            QMatrix4x4 shiftMatrix;
            shiftMatrix.translate(static_cast<float>(shift.x()), static_cast<float>(shift.y()), 0.0f);
            currProj = shiftMatrix * currProj;
        }

        m_projection = currProj;
    }
}

void GraphicsScene3dView::setNeedToResetStartPos(bool state)
{
    needToResetStartPos_ = state;
}

void GraphicsScene3dView::forceUpdateDatasetLlaRef()
{
    if (datasetPtr_) {
        auto ref = datasetPtr_->getLlaRef();
        m_camera->datasetLlaRef_ = ref.isInit ? ref : LLARef(m_camera->yerevanLla);
    }

    m_camera->viewLlaRef_ = m_camera->datasetLlaRef_;
    refreshSceneContentVisible();

    QQuickFramebufferObject::update();
}

bool GraphicsScene3dView::getMapViewState(LLARef& viewRef, double& lookAtN, double& lookAtE, double& distance, double& yawRad, double& pitchRad) const
{
    if (!m_camera || !m_camera->viewLlaRef_.isInit) {
        return false;
    }

    viewRef = m_camera->viewLlaRef_;
    lookAtN = static_cast<double>(m_camera->m_lookAt.x());
    lookAtE = static_cast<double>(m_camera->m_lookAt.y());
    distance = static_cast<double>(m_camera->m_distToFocusPoint);
    const QVector2D rot = m_camera->getRotAngle();
    yawRad = rot.x();
    pitchRad = rot.y();
    return true;
}

void GraphicsScene3dView::restoreMapViewState(const LLARef& viewRef, double lookAtN, double lookAtE, double distance, double yawRad, double pitchRad)
{
    if (!m_camera || !viewRef.isInit || !std::isfinite(lookAtN) || !std::isfinite(lookAtE)) {
        return;
    }

    m_camera->viewLlaRef_ = viewRef; // view frame restored verbatim; datasetLlaRef_ left intact
    m_camera->focusOnPosition(QVector3D(static_cast<float>(lookAtN), static_cast<float>(lookAtE), 0.0f));
    if (std::isfinite(distance) && distance > 0.0) {
        m_camera->setDistance(distance);
    }
    if (std::isfinite(yawRad) && std::isfinite(pitchRad)) {
        m_camera->setRotAngle(QVector2D(static_cast<float>(yawRad), static_cast<float>(pitchRad)));
        if (m_axesThumbnailCamera) {
            m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
        }
    }

    updateProjection();
    updatePlaneGrid();
    QQuickFramebufferObject::update();
    onCameraMoved();
}

bool GraphicsScene3dView::geoJsonEnabled() const
{
    return geoJsonEnabled_;
}

QObject* GraphicsScene3dView::geoJsonController() const
{
    return geoJsonController_;
}

QObject* GraphicsScene3dView::missionController() const
{
    return missionController_;
}

QObject* GraphicsScene3dView::missionRunController() const
{
    return missionRunController_;
}

void GraphicsScene3dView::setMissionPlan(mission::MissionPlanController* plan)
{
    missionController_->setPlan(plan);
}

void GraphicsScene3dView::setMissionRun(mission::MissionRunTracker* tracker)
{
    missionRunController_->setTracker(tracker);
}

void GraphicsScene3dView::setGoToPlacementArmed(bool armed)
{
    missionRunController_->setGoToArmed(armed);
}

void GraphicsScene3dView::setMissionEditorActive(bool active)
{
    if (missionEditorActive_ == active) {
        return;
    }
    missionEditorActive_ = active;
    missionBlockCameraMove_ = false;
    missionRunController_->setEditorActive(active);

    cancelCameraPoseAnim();
    animator_.cancel(ChHeading);
    cancelVScaleAnim();
    cancelWheelZoom();
    cancelKeyNudge();
    cancelFollowReturn();

    missionSafeArea_ = QRectF();
    missionRefitOnSafeArea_ = active;
    emit missionSafeAreaChanged();

    if (active) {
        missionSavedRotAngle_ = m_camera->getRotAngle();
        missionSavedDist_ = m_camera->m_distToFocusPoint;
        missionSavedLookAt_ = m_camera->m_lookAt;

        m_camera->resetZAxis();
        updateProjection();
        missionController_->setEditing(true);

        QVector3D minB;
        QVector3D maxB;
        if (missionController_->sceneBounds(minB, maxB)) {
            missionFitInView();
        } else {
            resetHeadingToNorth();
        }
    } else {
        missionController_->setEditing(false);
        m_camera->setRotAngle(missionSavedRotAngle_);
        m_axesThumbnailCamera->setRotAngle(missionSavedRotAngle_);
        m_camera->setDistance(missionSavedDist_);
        m_camera->focusOnPosition(missionSavedLookAt_);
        updateProjection();
    }

    dataZoomIndx_ = -1;
    updatePlaneGrid();
    updateMapView();
    refreshSceneContentVisible();
    QQuickFramebufferObject::update();
    onCameraMoved();

    if (!active && positionsLive_) {
        flyToLastPosition();
    }
}

void GraphicsScene3dView::setMissionSafeArea(const QRectF& rect)
{
    if (missionSafeArea_ == rect) {
        return;
    }
    missionSafeArea_ = rect;
    emit missionSafeAreaChanged();
    if (!missionEditorActive_) {
        return;
    }
    updateProjection();
    QQuickFramebufferObject::update();
    onCameraMoved();
    if (missionRefitOnSafeArea_ && rect.isValid()) {
        missionRefitOnSafeArea_ = false;
        missionFitInView();
    }
}

QPointF GraphicsScene3dView::missionProjectionShift() const
{
    if (!missionEditorActive_) {
        return {};
    }
    const QRectF visible = missionVisibleRect();
    const qreal w = std::max<qreal>(1.0, width());
    const qreal h = std::max<qreal>(1.0, height());
    return { 2.0 * (visible.center().x() - w * 0.5) / w, -2.0 * (visible.center().y() - h * 0.5) / h };
}

QRectF GraphicsScene3dView::missionVisibleRect() const
{
    const QRectF full(0.0, 0.0, width(), height());
    if (!missionEditorActive_ || !missionSafeArea_.isValid()) {
        return full;
    }
    const QRectF clipped = missionSafeArea_.intersected(full);
    return (clipped.width() >= 1.0 && clipped.height() >= 1.0) ? clipped : full;
}

void GraphicsScene3dView::missionFitInView()
{
    QVector3D minB;
    QVector3D maxB;
    if (!missionController_->sceneBounds(minB, maxB)) {
        return;
    }
    missionFocusBounds(minB, maxB);
}

void GraphicsScene3dView::missionFocusBounds(const QVector3D& minB, const QVector3D& maxB)
{
    const QVector3D center = (minB + maxB) * 0.5f;
    const float extent = std::max(maxB.x() - minB.x(), maxB.y() - minB.y());
    constexpr float kMinFitDistance = 250.0f;
    constexpr float kDegenerateExtent = 50.0f;

    cancelCameraPoseAnim();
    cancelWheelZoom();
    cancelKeyNudge();

    const QVector2D startRot = m_camera->getRotAngle();
    const float twoPi = 2.0f * static_cast<float>(M_PI);
    const float targetRotX = twoPi * std::round(startRot.x() / twoPi);
    const float startDist = static_cast<float>(m_camera->m_distToFocusPoint);
    const QVector3D startLookAt = m_camera->m_lookAt;
    float fitScale = 1.0f;
    const QRectF visible = missionVisibleRect();
    if (visible != QRectF(0.0, 0.0, width(), height())) {
        fitScale = static_cast<float>(height() / std::max<qreal>(1.0, std::min(visible.width(), visible.height())));
    }
    float targetDist = kMinFitDistance;
    if (extent >= kDegenerateExtent) {
        targetDist = std::max(static_cast<float>((extent * 0.5f) / std::tan(m_camera->fov() / 2.0f) * 1.6f * fitScale), kMinFitDistance);
    } else {
        targetDist = std::max(startDist, kMinFitDistance);
    }
    const QVector3D targetLookAt(center.x(), center.y(), 0.0f);

    animator_.start(ChPose, anim::MapReset,
                    [this, startRot, targetRotX, startDist, targetDist, startLookAt, targetLookAt](qreal value) -> void {
        if (!m_camera) {
            return;
        }
        const float t = static_cast<float>(value);
        const float dist = startDist + (targetDist - startDist) * t;
        const QVector3D lookAt = startLookAt * (1.0f - t) + targetLookAt * t;
        m_camera->setDistance(dist);
        m_camera->setRotAngle(QVector2D(startRot.x() + (targetRotX - startRot.x()) * t, startRot.y() * (1.0f - t)));
        m_camera->focusOnPosition(lookAt);
        if (m_axesThumbnailCamera) {
            m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
        }
        updateProjection();
        updatePlaneGrid();
        QQuickFramebufferObject::update();
        onCameraMoved();
    },
                    [this]() -> void {
        updateProjection();
        updatePlaneGrid();
        QQuickFramebufferObject::update();
        onCameraMoved();
    });
}

QObject* GraphicsScene3dView::usblLayer() const
{
    return usblLayerController_;
}

bool GraphicsScene3dView::syncLoupeOverlayVisible() const
{
    return syncLoupeOverlayVisible_;
}

int GraphicsScene3dView::syncLoupeEpochIndex() const
{
    return syncEpochIndex_;
}

float GraphicsScene3dView::syncLoupeDepthFrom() const
{
    return syncLoupeDepthFrom_;
}

float GraphicsScene3dView::syncLoupeDepthTo() const
{
    return syncLoupeDepthTo_;
}

float GraphicsScene3dView::syncLoupeCenterDepth() const
{
    return syncLoupeCenterDepth_;
}

bool GraphicsScene3dView::syncLoupeFlipY() const
{
    return syncLoupeFlipY_;
}

int GraphicsScene3dView::syncLoupeSize() const
{
    return syncLoupeSize_;
}

int GraphicsScene3dView::syncLoupeZoom() const
{
    return syncLoupeZoom_;
}

bool GraphicsScene3dView::syncLoupeZoomAdjusting() const
{
    return syncLoupeZoomAdjusting_;
}

void GraphicsScene3dView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickFramebufferObject::geometryChange(newGeometry, oldGeometry);

    if (newGeometry.size() != oldGeometry.size()) {
        QMetaObject::invokeMethod(this, [this]() {
            updateProjection();
            onCameraMoved();
        }, Qt::QueuedConnection);
    }
}

void GraphicsScene3dView::setSceneBoundingBoxVisible(bool visible)
{
    m_isSceneBoundingBoxVisible = visible;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::fitAllInView()
{
    cancelKeyNudge();

    auto maxSize = std::max(m_bounds.width(),
                            std::max(m_bounds.height(),
                                     m_bounds.length()));

    auto d = (maxSize/2.0f)/(std::tan(m_camera->fov()/2.0f)) * 2.0f;

    if(d>0)
        m_camera->setDistance(d);

    m_camera->focusOnPosition(m_bounds.center());

    updatePlaneGrid();

    QQuickFramebufferObject::update();

    onCameraMoved();
}

void GraphicsScene3dView::setIsometricView()
{
    m_camera->setIsometricView();
    m_axesThumbnailCamera->setIsometricView();

    fitAllInView();
    updatePlaneGrid();

    QQuickFramebufferObject::update();

    onCameraMoved();
}

void GraphicsScene3dView::setCameraAngles(qreal yawDeg, qreal pitchDeg)
{
    if (!m_camera || !m_axesThumbnailCamera) {
        return;
    }

    if (!qIsFinite(yawDeg) || !qIsFinite(pitchDeg)) {
        return;
    }

    cancelCameraPoseAnim();
    cancelWheelZoom();
    cancelKeyNudge();

    const qreal yawNorm = std::fmod(std::fmod(yawDeg, 360.0) + 360.0, 360.0);
    const qreal pitchClamped = std::clamp(pitchDeg, 0.0, 90.0);
    const QVector2D angles(static_cast<float>(qDegreesToRadians(yawNorm)),
                           static_cast<float>(qDegreesToRadians(pitchClamped)));
    m_camera->setRotAngle(angles);
    m_axesThumbnailCamera->setRotAngle(angles);

    updatePlaneGrid();
    QQuickFramebufferObject::update();
    onCameraMoved();
}

void GraphicsScene3dView::setCancelZoomView()
{
    setVerticalScale(1.0f);
}

void GraphicsScene3dView::setMapView() {
    cancelKeyNudge();

    auto datasetLlaRef = datasetPtr_->getLlaRef();
    if (datasetLlaRef.isInit) {
        m_camera->viewLlaRef_ = datasetPtr_->getLlaRef();
    }
    else {
        m_camera->viewLlaRef_ = m_camera->yerevanLla;
    }

    m_camera->setMapView();
    m_axesThumbnailCamera->setMapView();

    fitAllInView();
    updatePlaneGrid();

    QQuickFramebufferObject::update();

    onCameraMoved();
}

void GraphicsScene3dView::setMapViewAnimated()
{
    cancelCameraPoseAnim();
    cancelWheelZoom();
    cancelKeyNudge();

    if (!m_camera || !datasetPtr_) {
        return;
    }

    notifyManualCameraInteraction();

    auto datasetLlaRef = datasetPtr_->getLlaRef();
    if (datasetLlaRef.isInit) {
        m_camera->viewLlaRef_ = datasetLlaRef;
    }
    else {
        m_camera->viewLlaRef_ = m_camera->yerevanLla;
    }

    const float maxSize = std::max(m_bounds.width(), std::max(m_bounds.height(), m_bounds.length()));
    const float fitDist = (maxSize / 2.0f) / std::tan(m_camera->fov() / 2.0f) * 2.0f;

    const QVector2D startRot = m_camera->getRotAngle();
    const float startDist = static_cast<float>(m_camera->m_distToFocusPoint);
    const QVector3D startLookAt = m_camera->m_lookAt;

    const float twoPi = 2.0f * static_cast<float>(M_PI);
    const float targetRotX = twoPi * std::round(startRot.x() / twoPi);
    const float targetDist = (fitDist > 0.0f) ? fitDist : startDist;
    const QVector3D targetLookAt = m_bounds.center();

    animator_.start(ChPose, anim::MapReset,
                    [this, startRot, targetRotX, startDist, targetDist, startLookAt, targetLookAt](qreal value) -> void {
        if (!m_camera) {
            return;
        }
        const float t = static_cast<float>(value);
        const float rotX = startRot.x() + (targetRotX - startRot.x()) * t;
        const float rotY = startRot.y() * (1.0f - t);
        const float dist = startDist + (targetDist - startDist) * t;
        const QVector3D lookAt = startLookAt * (1.0f - t) + targetLookAt * t;

        m_camera->setDistance(dist);
        m_camera->setRotAngle(QVector2D(rotX, rotY));
        m_camera->focusOnPosition(lookAt);
        if (m_axesThumbnailCamera) {
            m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
        }
        updateProjection();
        updatePlaneGrid();
        QQuickFramebufferObject::update();
        onCameraMoved();
    },
                    [this]() -> void {
        setMapView();
    });
}

void GraphicsScene3dView::cancelCameraPoseAnim()
{
    animator_.cancel(ChPose);
}

void GraphicsScene3dView::queueWheelZoom(qreal steps, const QPointF& anchorPos)
{
    if (!m_camera || !std::isfinite(steps)) {
        return;
    }

    wheelZoomAnchor_ = anchorPos;

    // Same-direction events add up; a reversal cancels what is left instead of
    // queueing a zoom back and forth. The follower velocity must go with it —
    // it still points the old way and would overshoot on the first tick back.
    if (wheelZoomResidual_ * steps < 0.0) {
        wheelZoomResidual_ = 0.0;
        wheelZoomSmoother_.reset();
    }
    wheelZoomResidual_ = qBound(-kWheelMaxSteps, wheelZoomResidual_ + steps, kWheelMaxSteps);

    if (!wheelZoomTimer_->isActive()) {
        wheelZoomSmoother_.reset();
        wheelZoomTimer_->start();
    }
}

void GraphicsScene3dView::stepWheelZoom()
{
    if (!m_camera) {
        cancelWheelZoom();
        return;
    }

    const qreal before = wheelZoomResidual_;
    const qreal after = static_cast<qreal>(wheelZoomSmoother_.step(static_cast<float>(before), 0.0f, smooth::WheelZoom));
    const qreal applied = before - after;
    wheelZoomResidual_ = after;

    if (std::fabs(applied) > 1e-9) {
        zoomAroundScreenAnchor(applied, wheelZoomAnchor_);
        updatePlaneGrid();
        QQuickFramebufferObject::update();
        onCameraMoved();
    }

    if (std::fabs(wheelZoomResidual_) <= smooth::WheelZoom.deadband) {
        cancelWheelZoom();
    }
}

void GraphicsScene3dView::cancelWheelZoom()
{
    if (wheelZoomTimer_) {
        wheelZoomTimer_->stop();
    }
    wheelZoomResidual_ = 0.0;
    wheelZoomSmoother_.reset();
}

void GraphicsScene3dView::stepKeyNudge()
{
    auto drain = [](qreal& residual, Smoother& smoother) -> qreal {
        if (qFuzzyIsNull(residual)) {
            return 0.0;
        }
        const qreal before = residual;
        const qreal after = static_cast<qreal>(smoother.step(static_cast<float>(before), 0.0f, smooth::KeyNudge));
        residual = std::fabs(after) <= smooth::KeyNudge.deadband ? 0.0 : after;
        return before - residual;
    };

    qreal panX = keyPanResidual_.x();
    qreal panY = keyPanResidual_.y();
    const qreal appliedX = drain(panX, keyPanXSmoother_);
    const qreal appliedY = drain(panY, keyPanYSmoother_);
    keyPanResidual_ = QPointF(panX, panY);

    if (m_camera && (!qFuzzyIsNull(appliedX) || !qFuzzyIsNull(appliedY))) {
        const float dist = std::max(1.0f, static_cast<float>(m_camera->distForMapView()));
        const float step = std::max(5.0f, dist * 0.12f) * 0.2f;
        m_camera->m_lookAt.setX(m_camera->m_lookAt.x() + static_cast<float>(appliedX) * step);
        m_camera->m_lookAt.setY(m_camera->m_lookAt.y() + static_cast<float>(appliedY) * step);
        m_camera->updateViewMatrix();

        notifyManualCameraInteraction();
        updatePlaneGrid();
        QQuickFramebufferObject::update();
        onCameraMoved();
    }

    const qreal appliedScale = drain(keyVScaleResidual_, keyVScaleSmoother_);
    if (!qFuzzyIsNull(appliedScale)) {
        setVerticalScale(m_verticalScale + static_cast<float>(appliedScale));
    }

    if (keyPanResidual_.isNull() && qFuzzyIsNull(keyVScaleResidual_)) {
        keyNudgeTimer_->stop();
    }
}

void GraphicsScene3dView::cancelKeyNudge()
{
    if (keyNudgeTimer_) {
        keyNudgeTimer_->stop();
    }
    keyPanResidual_ = QPointF();
    keyVScaleResidual_ = 0.0;
    keyPanXSmoother_.reset();
    keyPanYSmoother_.reset();
    keyVScaleSmoother_.reset();
}

void GraphicsScene3dView::zoomButtonAnimated(qreal steps)
{
    if (!m_camera || !std::isfinite(steps) || std::fabs(steps) < 1e-6) {
        return;
    }

    cancelCameraPoseAnim();
    cancelWheelZoom();

    const QPointF anchor(width() * 0.5, height() * 0.5);
    auto prev = std::make_shared<double>(0.0);

    animator_.start(ChPose, anim::Zoom,
                    [this, anchor, steps, prev](qreal value) -> void {
        if (!m_camera) {
            return;
        }
        const double t = static_cast<double>(value);
        const double d = (t - *prev) * steps;
        *prev = t;
        if (std::fabs(d) > 1e-9) {
            zoomAroundScreenAnchor(d, anchor);
            updatePlaneGrid();
            QQuickFramebufferObject::update();
            onCameraMoved();
        }
    });
}

QVector3D GraphicsScene3dView::navigatorLeadOffset() const
{
    const float yawRadForDir = -m_camera->m_rotAngle.x();
    QVector3D forwardXY(std::cos(yawRadForDir), std::sin(yawRadForDir), 0.0f);
    if (!forwardXY.isNull()) {
        forwardXY.normalize();
    }
    const float dist = std::max(1.0f, m_camera->distForMapView()) * 0.7f;
    const float offset = std::min(std::max(10.0f, dist * 0.30f), dist * 0.85f);

    const float fixFovDeg = static_cast<float>(m_camera->fov()) * (1.0f + m_camera->getHeightAboveGround() / perspectiveEdge_);
    const float halfFovRad = qDegreesToRadians(fixFovDeg) * 0.5f;
    const float boatOffAxisRad = std::atan(kNavigatorBoatFrameFraction * std::tan(halfFovRad));
    const float pitch = m_camera->m_rotAngle.y();
    const float inFrameOffset = m_camera->m_distToFocusPoint * std::sin(boatOffAxisRad)
        / std::max(std::cos(pitch - boatOffAxisRad), 0.01f);

    return forwardXY * std::min(offset, inFrameOffset);
}

QVector3D GraphicsScene3dView::followSegmentPoint() const
{
    if (followSegDurS_ <= 0.0f || !followSegClock_.isValid()) {
        return followSegTo_;
    }
    const float u = std::clamp(static_cast<float>(followSegClock_.elapsed()) / 1000.0f / followSegDurS_, 0.0f, 1.0f);
    return followSegFrom_ + (followSegTo_ - followSegFrom_) * u;
}

bool GraphicsScene3dView::followSegmentDone() const
{
    return followSegDurS_ <= 0.0f || !followSegClock_.isValid()
        || static_cast<float>(followSegClock_.elapsed()) / 1000.0f >= followSegDurS_;
}

void GraphicsScene3dView::retargetFollow(const QVector3D& boatPos)
{
    if (!m_camera || !m_camera->isPerspective_) {
        return;
    }

    const QVector3D target(boatPos.x(), boatPos.y(), 1.0f);

    if (!smoothFollow_) {
        stopFollowTick();
        snapFollow(target);
        return;
    }

    const bool fresh = !followFixClock_.isValid() || followFixClock_.elapsed() > kFollowStaleMs;

    if (fresh) {
        followSegFrom_ = target;
        followSegDurS_ = 0.0f;
        followFixIntervalS_ = -1.0f;
    }
    else {
        const float measured = std::min(static_cast<float>(followFixClock_.elapsed()) / 1000.0f, kFollowMaxSegmentS);
        followFixIntervalS_ = followFixIntervalS_ < 0.0f
            ? measured
            : followFixIntervalS_ + (measured - followFixIntervalS_) * kFollowIntervalBlend;
        followSegFrom_ = followSegmentPoint();
        followSegDurS_ = followFixIntervalS_;
    }

    followSegTo_ = target;
    followSegClock_.start();
    followFixClock_.start();

    if (!followFrameTimer_->isActive()) {
        followNSmoother_.reset();
        followESmoother_.reset();
        m_camera->yawSmoother_.reset();
        m_camera->pitchSmoother_.reset();
        followNotifyClock_.invalidate();
        followFrameTimer_->start();
    }
}

bool GraphicsScene3dView::stepFollowRotation(bool instant)
{
    const bool headingTween = animator_.isActive(ChHeading);
    if (instant || headingTween) {
        m_camera->yawSmoother_.reset();
        m_camera->pitchSmoother_.reset();
    }
    if (headingTween) {
        return false;
    }

    const float twoPi = 2.0f * static_cast<float>(M_PI);
    bool settled = true;

    if (useAngleLocation_ && !isNorth_ && datasetPtr_) {
        const float yawDeg = datasetPtr_->tryRetLastValidYaw();
        if (std::isfinite(yawDeg)) {
            const float targetYaw = std::remainder(-qDegreesToRadians(yawDeg), twoPi);
            const float currentYaw = m_camera->m_rotAngle.x();
            const bool withinDeadband = std::fabs(std::remainder(targetYaw - currentYaw, twoPi)) <= smooth::FollowYaw.deadband;
            const float yaw = instant
                ? (withinDeadband ? currentYaw : targetYaw)
                : m_camera->yawSmoother_.stepAngle(currentYaw, targetYaw, smooth::FollowYaw);
            m_camera->m_rotAngle.setX(yaw);
            const float yawErr = std::fabs(std::remainder(targetYaw - yaw, twoPi));
            settled = yawErr <= smooth::FollowYaw.deadband + kFollowSettleRad;
        }
    }

    if (navigatorViewLocation_) {
        const float targetPitch = isNorth_ ? 0.0f : qDegreesToRadians(kMaxPitchDeg);
        const float pitch = instant
            ? targetPitch
            : std::clamp(m_camera->pitchSmoother_.step(m_camera->m_rotAngle.y(), targetPitch, smooth::FollowPitch),
                         0.0f, static_cast<float>(M_PI_2));
        m_camera->m_rotAngle.setY(pitch);
        settled = settled && std::fabs(targetPitch - pitch) <= kFollowSettleRad;
    }

    return settled;
}

void GraphicsScene3dView::snapFollow(const QVector3D& boatPos)
{
    stepFollowRotation(true);

    QVector3D goal = boatPos;
    if (navigatorViewLocation_) {
        goal += navigatorLeadOffset();
    }

    m_camera->focusOnPosition(goal);
    if (m_axesThumbnailCamera) {
        m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
    }

    updatePlaneGrid();
    QQuickFramebufferObject::update();
    onCameraMoved();
}

void GraphicsScene3dView::stepFollow()
{
    if (!m_camera || !datasetPtr_ || !m_camera->isPerspective_ || !smoothFollow_
        || !trackLastData_ || followSuspended_ || contactPlacementArmed_ || missionEditorActive_) {
        stopFollowTick();
        return;
    }

    const bool rotationSettled = stepFollowRotation(false);
    bool settled = rotationSettled && followSegmentDone();

    QVector3D goal = followSegmentPoint();
    if (navigatorViewLocation_) {
        goal += navigatorLeadOffset();
    }

    const float n = followNSmoother_.step(m_camera->m_lookAt.x(), goal.x(), smooth::FollowPos);
    const float e = followESmoother_.step(m_camera->m_lookAt.y(), goal.y(), smooth::FollowPos);
    settled = settled && std::fabs(goal.x() - n) <= kFollowSettleM && std::fabs(goal.y() - e) <= kFollowSettleM;

    m_camera->focusOnPosition(settled ? goal : QVector3D(n, e, goal.z()));
    if (m_axesThumbnailCamera) {
        m_axesThumbnailCamera->setRotAngle(m_camera->getRotAngle());
    }

    updatePlaneGrid();
    QQuickFramebufferObject::update();

    if (settled) {
        followFrameTimer_->stop();
        onCameraMoved();
        return;
    }

    if (!followNotifyClock_.isValid() || followNotifyClock_.elapsed() >= kFollowNotifyMs) {
        followNotifyClock_.start();
        onCameraMoved();
    }
}

void GraphicsScene3dView::stopFollowTick()
{
    if (followFrameTimer_ && followFrameTimer_->isActive()) {
        followFrameTimer_->stop();
        onCameraMoved();
    }
    followFixClock_.invalidate();
    followFixIntervalS_ = -1.0f;
}

void GraphicsScene3dView::setIdleMode()
{
    m_mode = Idle;

    clearComboSelectionRect();
    m_bottomTrack->resetVertexSelection();
    boatTrack_->clearSelectedEpoch();
    setSyncEpochIndex(-1);

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setVerticalScale(float scale)
{
    const float clamped = qBound(kVerticalScaleMin, scale, kVerticalScaleMax);
    if (m_verticalScale == clamped)
        return;

    m_verticalScale = clamped;

    if (auto* impl = dynamic_cast<SurfaceView::SurfaceViewRenderImplementation*>(surfaceView_->m_renderImpl); impl) {
        impl->setVerticalScale(m_verticalScale);
    }

    QQuickFramebufferObject::update();
    emit verticalScaleChanged();
}

void GraphicsScene3dView::resetVerticalScale()
{
    cancelVScaleAnim();
    cancelKeyNudge();

    const float start = m_verticalScale;
    if (std::fabs(start - 1.0f) < 1e-4f) {
        setVerticalScale(1.0f);
        return;
    }

    animator_.start(ChVScale, anim::VScale,
                    [this, start](qreal value) -> void {
        const float t = static_cast<float>(value);
        setVerticalScale(start + (1.0f - start) * t);
    },
                    [this]() -> void {
        setVerticalScale(1.0f);
    });
}

void GraphicsScene3dView::cancelVScaleAnim()
{
    animator_.cancel(ChVScale);
}

void GraphicsScene3dView::shiftCameraZAxis(float shift)
{
    m_camera->moveZAxis(shift);

    onCameraMoved();
}

void GraphicsScene3dView::setBottomTrackVertexSelectionMode()
{
    setIdleMode();

    m_mode = BottomTrackVertexSelectionMode;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setPolygonCreationMode()
{
    setIdleMode();

    m_mode = PolygonCreationMode;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setPolygonEditingMode()
{
    setIdleMode();

    m_mode = PolygonEditingMode;

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::setDataset(Dataset *dataset)
{
    if (!dataset) {
        return;
    }

    if (datasetPtr_) {
        QObject::disconnect(datasetPtr_);
    }

    datasetPtr_ = dataset;
    datasetState_ = static_cast<int>(datasetPtr_->getState());
    setSyncEpochIndex(-1);

    boatTrack_->setDatasetPtr(datasetPtr_);
    m_bottomTrack->setDatasetPtr(datasetPtr_);
    contacts_->setDatasetPtr(datasetPtr_);

    forceUpdateDatasetLlaRef();

    QObject::connect(datasetPtr_, &Dataset::bottomTrackUpdated,
                     this,      [this](const ChannelId& channelId, int lEpoch, int rEpoch, bool manual, bool redrawAll) -> void {
                         auto chList = datasetPtr_->channelsList();
                         if (!datasetPtr_ || chList.empty() || chList.first().channelId_ != channelId) {
                             return;
                         }
                         clearComboSelectionRect();
                         m_bottomTrack->isEpochsChanged(lEpoch, rEpoch, manual, redrawAll);

                     }, Qt::DirectConnection);

    QObject::connect(datasetPtr_, &Dataset::sonarPositionsUpdated,
                     this,      [this](int from, int to) -> void {
                         if (m_bottomTrack) {
                             m_bottomTrack->isEpochsChanged(from, to, false, false);
                         }
                     }, Qt::QueuedConnection);

    QObject::connect(datasetPtr_, &Dataset::usblSolutionAdded,
                     usblLayerController_, &UsblLayerController::onUsblSolution,
                     Qt::QueuedConnection);

    QObject::connect(datasetPtr_, &Dataset::updatedLlaRef,
                     this,      [this]() -> void {
                         forceUpdateDatasetLlaRef();
                         fitAllInView();
                         descendToFirstFix();
                     }, Qt::DirectConnection);

    QObject::connect(datasetPtr_, &Dataset::datasetStateChanged,
                     this,      &GraphicsScene3dView::onDatasetStateChanged,
                     Qt::DirectConnection);

    updateForceSingleZoomAutoState();
}

void GraphicsScene3dView::setIsOpeningFile(bool state)
{
    if (isOpeningFile_ == state) {
        return;
    }

    isOpeningFile_ = state;
    updateForceSingleZoomAutoState();

    if (!isOpeningFile_ && (isUpdateMosaic_ || isUpdateSurface_)) {
        dataZoomIndx_ = -1; // make sure current zoom is resent after file-open phase
        onCameraMoved();
    }
}

void GraphicsScene3dView::onDatasetStateChanged(int state)
{
    if (datasetState_ == state) {
        return;
    }

    datasetState_ = state;
    updateForceSingleZoomAutoState();
}

void GraphicsScene3dView::setDataProcessorPtr(DataProcessor *dataProcessorPtr)
{
    dataProcessorPtr_ = dataProcessorPtr;

    m_bottomTrack->setDataProcessorPtr(dataProcessorPtr_);
}

void GraphicsScene3dView::addPoints(QVector<QVector3D> positions, QColor color, float width) {
    for(int i = 0; i < positions.size(); i++) {
        auto p = std::make_shared<PointObject>();
        p->setPosition(positions[i]);
        p->setColor(color);
        p->setWidth(width);
        pointGroup()->append(p);
    }
}

void GraphicsScene3dView::setQmlRootObject(QObject* object)
{
    qmlRootObject_ = object;
}

void GraphicsScene3dView::setQmlAppEngine(QQmlApplicationEngine* engine)
{
    Contacts::setQmlInstance(contacts_.get(), engine);

    connect(&core,
            &Core::needForceZoomingChanged,
            this,
            &GraphicsScene3dView::updateForceSingleZoomAutoState,
            Qt::UniqueConnection);
}

void GraphicsScene3dView::updateBounds()
{
    m_bounds = boatTrack_->bounds()
                   //.merge(isobathsView_->bounds())
                   .merge(m_bottomTrack->bounds())
                   .merge(boatTrack_->bounds())
                   .merge(m_polygonGroup->bounds())
                   .merge(m_pointGroup->bounds())
                   .merge(surfaceView_->bounds())
                   .merge(imageView_->bounds());

    updatePlaneGrid();

    QQuickFramebufferObject::update();
}

void GraphicsScene3dView::updatePlaneGrid()
{
    m_planeGrid->setPlane(m_bounds.bottom());
    m_planeGrid->setCellSize(10);
    // if(m_camera->distToFocusPoint() < 65)
    //     m_planeGrid->setCellSize(1);
    // if(m_camera->distToFocusPoint() >= 65 && m_camera->distToFocusPoint() <= 130)
    //     m_planeGrid->setCellSize(3);
    // if(m_camera->distToFocusPoint() >= 130 && m_camera->distToFocusPoint() <= 230)
    //     m_planeGrid->setCellSize(5);
    // if(m_camera->distToFocusPoint() > 230)
    //     m_planeGrid->setCellSize(10);
}

void GraphicsScene3dView::clearComboSelectionRect()
{
    m_comboSelectionRect = { 0, 0, 0, 0 };
}

void GraphicsScene3dView::initAutoDistTimer()
{
    if (testingTimer_) {
        return;
    }

    testingTimer_ = new QTimer();
    const std::chrono::milliseconds tStep(1);
    testingTimer_->setInterval(tStep);

    QObject::connect(testingTimer_, &QTimer::timeout, this, [this]()
                     {
                        // зум
                        static float distValue = 10.0f;
                        static float distStep  = 100.0f;
                        const  float minHeight = 10.0f;
                        const  float maxHeight = 50000.0f;
                        distValue += distStep;
                        if (distValue >= maxHeight) {
                            distValue = maxHeight;
                            distStep = -distStep;
                        }
                        else if (distValue <= minHeight) {
                            distValue = minHeight;
                            distStep = -distStep;
                        }
                        m_camera->setDistance(static_cast<qreal>(distValue));

                        // движение по кругу
                        static float angleRad     = 0.0f;
                        const  float angularSpeed = 0.001f;
                        angleRad += angularSpeed;
                        if (angleRad > 2.0f * M_PI) {
                            angleRad -= 2.0f * M_PI;
                        }
                        const float radiusKm = 100.0;
                        const float radiusMeters = radiusKm * 1000.0;
                        const float x = radiusMeters * qCos(angleRad);
                        const float y = radiusMeters * qSin(angleRad);
                        const float z = 0.0;
                        m_camera->focusOnPosition(QVector3D(x, y, z));

                        onCameraMoved();
                     });

    testingTimer_->start();
}

QVector3D GraphicsScene3dView::geojsonToScene(const GeoJsonCoord& c) const
{
    const double z = c.hasZ ? c.z : 0.0;
    LLA lla(c.lat, c.lon, z);
    NED ned(&lla, &m_camera->viewLlaRef_, m_camera->getIsPerspective());
    if(!isfinite(ned.d)){
        ned.d = 0.0;
    }
    return QVector3D(static_cast<float>(ned.n), static_cast<float>(ned.e), static_cast<float>(-ned.d));
}

GeoJsonCoord GraphicsScene3dView::sceneToGeojson(const QVector3D& p) const
{
    NED ned(static_cast<double>(p.x()), static_cast<double>(p.y()), static_cast<double>(-p.z()));
    LLA lla(&ned, &m_camera->viewLlaRef_, m_camera->getIsPerspective());

    GeoJsonCoord c;
    c.lon = lla.longitude;
    c.lat = lla.latitude;
    c.z = std::isfinite(lla.altitude) ? lla.altitude : 0.0;
    c.hasZ = std::isfinite(lla.altitude);

    return c;
}

bool GraphicsScene3dView::pickGeoJsonVertex(qreal x, qreal y, QString& outFeatureId, int& outVertexIndex, QVector3D& outWorld) const
{
    const auto& doc = geoJsonController_->document();
    if (doc.features.isEmpty()) {
        return false;
    }

    const QRect viewport = boundingRect().toRect();
    const QPointF target(x, height() - y);
    const QMatrix4x4 mv = m_camera->m_view * m_model;

    const float thresholdPx = 14.0f;
    float best = thresholdPx;
    bool found = false;

    for (const auto& f : doc.features) {
        for (int i = 0; i < f.coords.size(); ++i) {
            const QVector3D world = geojsonToScene(f.coords.at(i));
            const QVector3D win = world.project(mv, m_projection, viewport);
            const QPointF p(win.x(), win.y());
            const float dist = static_cast<float>(QLineF(p, target).length());
            if (dist < best) {
                best = dist;
                outFeatureId = f.id;
                outVertexIndex = i;
                outWorld = world;
                found = true;
            }
        }
    }

    return found;
}

bool GraphicsScene3dView::pickGeoJsonSegmentMidpoint(qreal x, qreal y, QString& outFeatureId, int& outInsertIndex, QVector3D& outWorld) const
{
    const auto features = geoJsonController_->visibleFeatures();
    if (features.isEmpty()) {
        return false;
    }

    const QRect viewport = boundingRect().toRect();
    const QPointF target(x, height() - y);
    const QMatrix4x4 mv = m_camera->m_view * m_model;

    const float thresholdPx = 12.0f;
    float best = thresholdPx;
    bool found = false;

    auto considerMid = [&](const QString& fid, int insertIndex, const QVector3D& world) {
        const QVector3D win = world.project(mv, m_projection, viewport);
        const QPointF p(win.x(), win.y());
        const float dist = static_cast<float>(QLineF(p, target).length());
        if (dist < best) {
            best = dist;
            outFeatureId = fid;
            outInsertIndex = insertIndex;
            outWorld = world;
            found = true;
        }
    };

    auto nearlyEqual = [](const QVector3D& a, const QVector3D& b) {
        return (a - b).lengthSquared() <= 1e-10f;
    };

    for (const auto* fptr : features) {
        if (!fptr) {
            continue;
        }
        const auto& f = *fptr;
        if (f.geomType == GeoJsonGeometryType::LineString) {
            if (f.coords.size() < 2) {
                continue;
            }
            for (int i = 0; i + 1 < f.coords.size(); ++i) {
                const QVector3D a = geojsonToScene(f.coords.at(i));
                const QVector3D b = geojsonToScene(f.coords.at(i + 1));
                considerMid(f.id, i + 1, (a + b) * 0.5f);
            }
        } else if (f.geomType == GeoJsonGeometryType::Polygon) {
            if (f.coords.size() < 3) {
                continue;
            }
            QVector<QVector3D> pts;
            pts.reserve(f.coords.size());
            for (const auto& c : f.coords) {
                pts.push_back(geojsonToScene(c));
            }
            const bool closed = (pts.size() >= 4 && nearlyEqual(pts.first(), pts.last()));
            const int count = pts.size();
            if (closed) {
                for (int i = 0; i + 1 < count; ++i) {
                    considerMid(f.id, i + 1, (pts[i] + pts[i + 1]) * 0.5f);
                }
            } else {
                for (int i = 0; i < count; ++i) {
                    const int next = (i + 1) % count;
                    const int insertIndex = (i + 1 == count) ? count : (i + 1);
                    considerMid(f.id, insertIndex, (pts[i] + pts[next]) * 0.5f);
                }
            }
        }
    }

    return found;
}

bool GraphicsScene3dView::pickGeoJsonFeature(qreal x, qreal y, QString& outFeatureId) const
{
    const auto features = geoJsonController_->visibleFeatures();
    if (features.isEmpty()) {
        return false;
    }

    const QRect viewport = boundingRect().toRect();
    const QPointF target(x, height() - y);
    const QMatrix4x4 mv = m_camera->m_view * m_model;

    const float thresholdPx = 6.0f;
    float best = thresholdPx;
    bool found = false;

    auto distPointSegment = [](const QPointF& p, const QPointF& a, const QPointF& b) -> float {
        const QPointF ab = b - a;
        const double ab2 = ab.x() * ab.x() + ab.y() * ab.y();
        if (ab2 <= 1e-6) {
            const QPointF d = p - a;
            return static_cast<float>(std::sqrt(d.x() * d.x() + d.y() * d.y()));
        }
        const QPointF ap = p - a;
        double t = (ap.x() * ab.x() + ap.y() * ab.y()) / ab2;
        t = std::max(0.0, std::min(1.0, t));
        const QPointF proj(a.x() + ab.x() * t, a.y() + ab.y() * t);
        const QPointF d = p - proj;
        return static_cast<float>(std::sqrt(d.x() * d.x() + d.y() * d.y()));
    };

    auto pointInPolygon = [](const QPointF& p, const QVector<QPointF>& poly) -> bool {
        bool inside = false;
        for (int i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
            const QPointF& pi = poly[i];
            const QPointF& pj = poly[j];
            const bool intersect = ((pi.y() > p.y()) != (pj.y() > p.y())) &&
                                   (p.x() < (pj.x() - pi.x()) * (p.y() - pi.y()) / (pj.y() - pi.y() + 1e-9) + pi.x());
            if (intersect) {
                inside = !inside;
            }
        }
        return inside;
    };

    for (const auto* fptr : features) {
        if (!fptr) {
            continue;
        }
        const auto& f = *fptr;
        if (f.geomType == GeoJsonGeometryType::LineString) {
            if (f.coords.size() < 2) {
                continue;
            }
            QVector<QPointF> pts;
            pts.reserve(f.coords.size());
            for (const auto& c : f.coords) {
                const QVector3D win = geojsonToScene(c).project(mv, m_projection, viewport);
                pts.push_back(QPointF(win.x(), win.y()));
            }
            for (int i = 0; i + 1 < pts.size(); ++i) {
                const float d = distPointSegment(target, pts[i], pts[i + 1]);
                if (d < best) {
                    best = d;
                    outFeatureId = f.id;
                    found = true;
                }
            }
        } else if (f.geomType == GeoJsonGeometryType::Polygon) {
            if (f.coords.size() < 3) {
                continue;
            }
            QVector<QPointF> pts;
            pts.reserve(f.coords.size());
            for (const auto& c : f.coords) {
                const QVector3D win = geojsonToScene(c).project(mv, m_projection, viewport);
                pts.push_back(QPointF(win.x(), win.y()));
            }
            if (pts.size() >= 2 && pts.first() == pts.last()) {
                pts.removeLast();
            }
            if (pts.size() >= 3 && pointInPolygon(target, pts)) {
                outFeatureId = f.id;
                return true;
            }
        } else if (f.geomType == GeoJsonGeometryType::Point) {
            if (f.coords.isEmpty()) {
                continue;
            }
            const QVector3D win = geojsonToScene(f.coords.first()).project(mv, m_projection, viewport);
            const QPointF p(win.x(), win.y());
            const float d = static_cast<float>(QLineF(p, target).length());
            if (d < best) {
                best = d;
                outFeatureId = f.id;
                found = true;
            }
        }
    }

    return found;
}

void GraphicsScene3dView::stopGeoJsonDrag()
{
    geoJsonDragging_ = false;
    geoJsonDragFeatureId_.clear();
    geoJsonDragVertexIndex_ = -1;
}

void GraphicsScene3dView::rebuildGeoJsonLayerIfNeeded()
{
    if (!geoJsonEnabled_ || !geoJsonLayer_ || !geoJsonController_) {
        return;
    }

    const bool persp = m_camera->getIsPerspective();
    const bool viewRefChanged = (geoJsonLastViewRef_ != m_camera->viewLlaRef_);
    const bool perspChanged = (geoJsonLastPerspective_ != persp);
    if (!geoJsonRenderDirty_ && !viewRefChanged && !perspChanged) {
        return;
    }

    geoJsonLastViewRef_ = m_camera->viewLlaRef_;
    geoJsonLastPerspective_ = persp;
    geoJsonRenderDirty_ = false;

    GeoJsonLayer::RenderData rd;
    rd.enabled = true;

    bool boundsInit = false;
    float minX = 0.0f, maxX = 0.0f, minY = 0.0f, maxY = 0.0f, minZ = 0.0f, maxZ = 0.0f;
    auto consider = [&](const QVector3D& p) {
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z())) {
            return;
        }
        if (!boundsInit) {
            boundsInit = true;
            minX = maxX = p.x();
            minY = maxY = p.y();
            minZ = maxZ = p.z();
            return;
        }
        minX = std::min(minX, p.x());
        maxX = std::max(maxX, p.x());
        minY = std::min(minY, p.y());
        maxY = std::max(maxY, p.y());
        minZ = std::min(minZ, p.z());
        maxZ = std::max(maxZ, p.z());
    };

    auto withOpacity = [](QColor c, float opacity01) -> QColor {
        const float o = std::max(0.0f, std::min(1.0f, opacity01));
        c.setAlphaF(o);
        return c;
    };

    const auto features = geoJsonController_->visibleFeatures();
    const bool drawingActive = geoJsonController_->drawing();
    const QString drawingId = drawingActive ? geoJsonController_->drawingFeatureId() : QString();
    for (const auto* fptr : features) {
        if (!fptr) {
            continue;
        }
        const auto& f = *fptr;
        if (drawingActive && !drawingId.isEmpty() && f.id == drawingId) {
            continue;
        }
        if (f.geomType == GeoJsonGeometryType::Point) {
            if (f.coords.isEmpty()) {
                continue;
            }
            GeoJsonLayer::Marker m;
            m.featureId = f.id;
            m.vertexIndex = 0;
            m.world = geojsonToScene(f.coords.first());
            consider(m.world);
            m.color = f.style.markerColor;
            m.color.setAlpha(230);
            m.sizePx = (f.style.markerSizePx > 0.0) ? static_cast<float>(f.style.markerSizePx) : 11.0f;
            m.shape = GeoJsonLayer::Marker::Shape::Circle;
            rd.markers.push_back(std::move(m));
            continue;
        }

        if (f.geomType == GeoJsonGeometryType::LineString) {
            if (f.coords.size() < 2) {
                continue;
            }

            GeoJsonLayer::Line line;
            line.id = f.id;
            line.points.reserve(f.coords.size());
            for (const auto& c : f.coords) {
                const auto p = geojsonToScene(c);
                consider(p);
                line.points.push_back(p);
            }

            const QColor stroke = withOpacity(f.style.stroke, static_cast<float>(f.style.strokeOpacity));
            line.color = stroke;
            line.widthPx = (f.style.strokeWidthPx > 0.0) ? static_cast<float>(f.style.strokeWidthPx) : 3.0f;
            rd.lines.push_back(std::move(line));

            for (int i = 0; i < f.coords.size(); ++i) {
                GeoJsonLayer::Marker m;
                m.featureId = f.id;
                m.vertexIndex = i;
                m.world = geojsonToScene(f.coords.at(i));
                consider(m.world);
                m.color = QColor(255, 255, 255, 230);
                m.sizePx = 8.0f;
                m.shape = GeoJsonLayer::Marker::Shape::Circle;
                rd.markers.push_back(std::move(m));
            }

            for (int i = 0; i + 1 < f.coords.size(); ++i) {
                const QVector3D a = geojsonToScene(f.coords.at(i));
                const QVector3D b = geojsonToScene(f.coords.at(i + 1));
                GeoJsonLayer::Marker m;
                m.featureId = f.id;
                m.vertexIndex = -1;
                m.world = (a + b) * 0.5f;
                consider(m.world);
                m.color = QColor(255, 255, 255, 230);
                m.sizePx = 6.0f;
                m.shape = GeoJsonLayer::Marker::Shape::Plus;
                rd.markers.push_back(std::move(m));
            }
            continue;
        }

        if (f.geomType == GeoJsonGeometryType::Polygon) {
            if (f.coords.size() < 3) {
                continue;
            }

            QVector<QVector3D> ring;
            ring.reserve(f.coords.size());
            for (const auto& c : f.coords) {
                const auto p = geojsonToScene(c);
                consider(p);
                ring.push_back(p);
            }
            if (ring.size() >= 4 && ring.first() == ring.last()) {
                ring.removeLast();
            }

            GeoJsonLayer::Polygon poly;
            poly.id = f.id;
            poly.ring = ring;
            poly.strokeColor = withOpacity(f.style.stroke, static_cast<float>(f.style.strokeOpacity));
            poly.strokeWidthPx = (f.style.strokeWidthPx > 0.0) ? static_cast<float>(f.style.strokeWidthPx) : 2.0f;
            poly.fillColor = withOpacity(f.style.fill, static_cast<float>(f.style.fillOpacity));
            rd.polygons.push_back(std::move(poly));

            for (int i = 0; i < ring.size(); ++i) {
                GeoJsonLayer::Marker m;
                m.featureId = f.id;
                m.vertexIndex = i;
                m.world = ring.at(i);
                consider(m.world);
                m.color = QColor(255, 255, 255, 230);
                m.sizePx = 8.0f;
                m.shape = GeoJsonLayer::Marker::Shape::Circle;
                rd.markers.push_back(std::move(m));
            }

            const bool closed = (f.coords.size() >= 4 && ring.size() + 1 == f.coords.size());
            const int coordCount = f.coords.size();
            const int segmentCount = closed ? (coordCount - 1) : ring.size();
            for (int i = 0; i < segmentCount; ++i) {
                const int next = closed ? (i + 1) : ((i + 1) % ring.size());
                const QVector3D a = closed ? geojsonToScene(f.coords.at(i)) : ring.at(i);
                const QVector3D b = closed ? geojsonToScene(f.coords.at(i + 1)) : ring.at(next);
                GeoJsonLayer::Marker m;
                m.featureId = f.id;
                m.vertexIndex = -1;
                m.world = (a + b) * 0.5f;
                consider(m.world);
                m.color = QColor(255, 255, 255, 230);
                m.sizePx = 6.0f;
                m.shape = GeoJsonLayer::Marker::Shape::Plus;
                rd.markers.push_back(std::move(m));
            }
            continue;
        }
    }

    const auto tool = static_cast<GeoJsonController::Tool>(geoJsonController_->tool());
    const auto& draft = geoJsonController_->draftCoords();
    if ((tool == GeoJsonController::DrawLine || tool == GeoJsonController::DrawPolygon) && !draft.isEmpty()) {
        rd.draftActive = true;
        rd.draftIsPolygon = (tool == GeoJsonController::DrawPolygon);
        rd.draftPoints.reserve(draft.size());
        for (const auto& c : draft) {
            rd.draftPoints.push_back(geojsonToScene(c));
        }
        rd.draftPreviewActive = geoJsonController_->previewActive();
        if (rd.draftPreviewActive) {
            rd.draftPreviewPoint = geojsonToScene(geoJsonController_->previewCoord());
        }

        for (int i = 0; i < draft.size(); ++i) {
            GeoJsonLayer::Marker m;
            m.featureId = drawingId;
            m.vertexIndex = i;
            m.world = geojsonToScene(draft.at(i));
            consider(m.world);
            m.color = QColor(255, 255, 255, 230);
            m.sizePx = 8.0f;
            m.shape = GeoJsonLayer::Marker::Shape::Circle;
            rd.markers.push_back(std::move(m));
        }
    }

    const QString selectedId = geoJsonController_->selectedFeatureId();
    const int selectedVertex = geoJsonController_->selectedVertexIndex();
    if (!selectedId.isEmpty()) {
        for (const auto* fptr : features) {
            if (!fptr) {
                continue;
            }
            const auto& f = *fptr;
            if (f.id != selectedId) {
                continue;
            }

            const QColor hiColor(255, 215, 0, 230);
            if (f.geomType == GeoJsonGeometryType::LineString) {
                GeoJsonLayer::Line hl;
                hl.id = f.id;
                hl.points.reserve(f.coords.size());
                for (const auto& c : f.coords) {
                    hl.points.push_back(geojsonToScene(c));
                }
                hl.color = hiColor;
                hl.widthPx = std::max(2.0f, static_cast<float>(f.style.strokeWidthPx) + 2.0f);
                rd.highlightLines.push_back(std::move(hl));
            } else if (f.geomType == GeoJsonGeometryType::Polygon) {
                QVector<QVector3D> ring;
                ring.reserve(f.coords.size());
                for (const auto& c : f.coords) {
                    ring.push_back(geojsonToScene(c));
                }
                if (ring.size() >= 4 && ring.first() == ring.last()) {
                    ring.removeLast();
                }
                GeoJsonLayer::Polygon hp;
                hp.id = f.id;
                hp.ring = ring;
                hp.strokeColor = hiColor;
                hp.strokeWidthPx = std::max(2.0f, static_cast<float>(f.style.strokeWidthPx) + 2.0f);
                rd.highlightPolygons.push_back(std::move(hp));
            } else if (f.geomType == GeoJsonGeometryType::Point) {
                if (!f.coords.isEmpty()) {
                    rd.selectedActive = true;
                    rd.selectedWorld = geojsonToScene(f.coords.first());
                    consider(rd.selectedWorld);
                }
            }

            if (selectedVertex >= 0 && selectedVertex < f.coords.size()) {
                rd.selectedActive = true;
                rd.selectedWorld = geojsonToScene(f.coords.at(selectedVertex));
                consider(rd.selectedWorld);
            }
            break;
        }
    }

    if (boundsInit) {
        geoJsonBounds_ = Cube(minX, maxX, minY, maxY, minZ, maxZ);
    }
    else {
        geoJsonBounds_ = Cube();
    }

    geoJsonLayer_->setRenderData(std::move(rd));
}

std::tuple<float, float, float, float> GraphicsScene3dView::getFieldViewDim() const
{
    return getFieldViewDim(QRectF(0.0, 0.0, width(), height()));
}

std::tuple<float, float, float, float> GraphicsScene3dView::getFieldViewDim(const QRectF& screenRect) const
{
    float reductorFactor = -0.05f;
    QVector<QPair<float, float>> cornerMultipliers = {
        {       reductorFactor,         reductorFactor }, // lt
        {       reductorFactor,  1.0f - reductorFactor }, // lb
        {1.0f - reductorFactor , 1.0f - reductorFactor }, // rb
        {1.0f - reductorFactor ,        reductorFactor }  // rt
    };

    // calc ned
    float minX = std::numeric_limits<float>::max();
    float minY = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    float maxY = std::numeric_limits<float>::lowest();

    for (const auto& multiplier : cornerMultipliers) {
        float currWidth  = static_cast<float>(screenRect.x() + screenRect.width() * multiplier.first);
        float currHeight = static_cast<float>(height() - (screenRect.y() + screenRect.height() * multiplier.second));

        QVector3D point;
        if (m_camera->getIsPerspective()) {
            auto toOrigin = QVector3D(currWidth, currHeight, -1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto toEnd = QVector3D(currWidth, currHeight,  1.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
            auto toDist = (toEnd - toOrigin).normalized();
            point = calculateIntersectionPoint(toOrigin, toDist, 0);
        }
        else {
            point = QVector3D(currWidth, currHeight, 0.0f).unproject(m_camera->m_view * m_model, m_projection, boundingRect().toRect());
        }

        if (point == QVector3D()) {
            // Up-tilted ray from a near camera can miss the ground plane on far corners.
            // Skip the failed corner but accept bounds from the corners that did project —
            // otherwise close-camera views emit no rect at all and mosaic paint stalls.
            continue;
        }

        minX = std::min(minX, point.x());
        minY = std::min(minY, point.y());
        maxX = std::max(maxX, point.x());
        maxY = std::max(maxY, point.y());
    }

    return { minX, maxX, minY, maxY };
}

void GraphicsScene3dView::refreshSceneContentVisible()
{
    const bool visible = m_camera && !m_camera->getIsFarAwayFromOriginLla();
    if (sceneContentVisible_ != visible) {
        sceneContentVisible_ = visible;
        emit sceneContentVisibleChanged();
    }
}

void GraphicsScene3dView::onCameraMoved()
{    
    const bool forceSingleZoom = core.getNeedForceZooming() && forceSingleZoomEnabled_;
    int forcedZoom = forceSingleZoomValue_;
    if (forceSingleZoom) {
        if (auto mip = core.getMosaicIndexProviderPtr()) {
            const int minZoom = mip->getMaxZoom();
            const int maxZoom = mip->getMinZoom();
            if (forcedZoom < minZoom) forcedZoom = minZoom;
            if (forcedZoom > maxZoom) forcedZoom = maxZoom;
        }

        const auto range = zoomDistanceRangeFor(forcedZoom);
        const float dist = m_camera->distForMapView();
        const bool needSnap = forceSingleZoomSnapPending_ || !forceSingleZoomWasActive_;
        if (needSnap) {
            m_camera->setDistance(zoomDistanceMid(range));
            forceSingleZoomSnapPending_ = false;
        }
        else if (dist < range.min || dist > range.max) {
            m_camera->setDistance(std::clamp(dist, range.min, range.max));
        }
    }
    else {
        forceSingleZoomSnapPending_ = false;
    }
    forceSingleZoomWasActive_ = forceSingleZoom;

    updateProjection();
    refreshSceneContentVisible();

    int currZoom = pickZoomByDistance(m_camera->distForMapView());

    //currZoom = 2; // 1 - best, 7 (test)
    if (forceSingleZoom) {
        currZoom = forcedZoom;
    }

    if (currZoom != dataZoomIndx_) {
        //qDebug() << "           CHANGED ZOOM" << currZoom;
        dataZoomIndx_ = currZoom;
        emit sendDataZoom(dataZoomIndx_);
    }
    refreshSyncLoupePreview();

    const auto [minX, maxX, minY, maxY] = getFieldViewDim();
    if (qFuzzyCompare(minX, std::numeric_limits<float>::max())    ||
        qFuzzyCompare(minY, std::numeric_limits<float>::max())    ||
        qFuzzyCompare(maxX, std::numeric_limits<float>::lowest()) ||
        qFuzzyCompare(maxY, std::numeric_limits<float>::lowest())) {
        return;
    }

    lastMinX_ = minX;
    lastMaxX_ = maxX;
    lastMinY_ = minY;
    lastMaxY_ = maxY;

    bool canRequest{ true };
    if (m_camera->getAngleToGround() > 5.0f) {
        const float maxSideSize = 14000.f;
        float maxS = std::pow(maxSideSize, 2.0f);
        float rectArea = std::fabs(lastMaxX_ - lastMinX_) * std::fabs(lastMaxY_ - lastMinY_);
        if (rectArea > maxS) { // TODO: using Z coeff
            canRequest = false;
        }
    }
    if (!canRequest) {
        emit sendLlaRef(m_camera->viewLlaRef_); //
        return;
    }

    updateMapView();
    updateViews();
}

void GraphicsScene3dView::updateMapView()
{
    if (!mapView_->isVisible()) {
        return;
    }

    rebuildGeoJsonLayerIfNeeded();

    QVector<LLA> llaVerts;

    float dist = m_camera->distForMapView();
    cameraIsMoveUp_ = dist > lastCameraDist_;
    lastCameraDist_ = dist;

    NED ltNed(lastMinX_, lastMinY_, 0.0);
    NED lbNed(lastMinX_, lastMaxY_, 0.0);
    NED rbNed(lastMaxX_, lastMaxY_, 0.0);
    NED rtNed(lastMaxX_, lastMinY_, 0.0);
    LLA ltLla(&ltNed, &m_camera->viewLlaRef_, m_camera->getIsPerspective());
    LLA lbLla(&lbNed, &m_camera->viewLlaRef_, m_camera->getIsPerspective());
    LLA rbLla(&rbNed, &m_camera->viewLlaRef_, m_camera->getIsPerspective());
    LLA rtLla(&rtNed, &m_camera->viewLlaRef_, m_camera->getIsPerspective());

    ltLla.latitude = map::clampLatitude(ltLla.latitude);
    lbLla.latitude = map::clampLatitude(lbLla.latitude);
    rbLla.latitude = map::clampLatitude(rbLla.latitude);
    rtLla.latitude = map::clampLatitude(rtLla.latitude);

    double edge = 180.0;
    if (ltLla.longitude >  edge) ltLla.longitude =  edge;
    if (ltLla.longitude < -edge) ltLla.longitude = -edge;
    if (lbLla.longitude >  edge) lbLla.longitude =  edge;
    if (lbLla.longitude < -edge) lbLla.longitude = -edge;
    if (rbLla.longitude >  edge) rbLla.longitude =  edge;
    if (rbLla.longitude < -edge) rbLla.longitude = -edge;
    if (rtLla.longitude >  edge) rtLla.longitude =  edge;
    if (rtLla.longitude < -edge) rtLla.longitude = -edge;

    llaVerts.append(LLA(ltLla.latitude, ltLla.longitude, dist));
    llaVerts.append(LLA(lbLla.latitude, lbLla.longitude, dist));
    llaVerts.append(LLA(rbLla.latitude, rbLla.longitude, dist));
    llaVerts.append(LLA(rtLla.latitude, rtLla.longitude, dist));

    emit sendRectRequest(llaVerts, m_camera->getIsPerspective(), m_camera->viewLlaRef_, cameraIsMoveUp_, m_camera->getCameraTilt());
}

void GraphicsScene3dView::calcVisEpochIndxs()
{

}

void GraphicsScene3dView::updateViews()
{
    if (isUpdateMosaic_ || isUpdateSurface_) {
        emit sendDataRectRequest(lastMinX_, lastMinY_, lastMaxX_, lastMaxY_);
    }

    // if (isobathsView_) {
    //     isobathsView_->setCameraDistToFocusPoint(m_camera->distForMapView());
    // }
    if (surfaceView_) {
        surfaceView_->setCameraDistToFocusPoint(m_camera->distForMapView());
    }
}

void GraphicsScene3dView::onPositionAdded(uint64_t indx)
{
    if (!datasetPtr_) {
        return;
    }

    auto* epPtr = datasetPtr_->fromIndex(indx);
    if (!epPtr) {
        return;
    }

    const Position boatPos = epPtr->getPositionGNSS();
    if (!boatPos.ned.isCoordinatesValid()) {
        return;
    }

    const bool wasLive = positionsLive_;
    positionsLive_ = true;
    positionsLiveTimer_->start();
    if (!wasLive && !contactPlacementArmed_) {
        releaseFollowAfterContact();
    }

    boatTrack_->onPositionAdded(indx); // сюда лодка

    // Yaw
    float lastYaw = datasetPtr_->getLastYaw();
    if (!std::isfinite(lastYaw)) {
        lastYaw = datasetPtr_->getLastArtificalYaw();
    }

    QVector3D boatPosVec3D = QVector3D(boatPos.ned.n, boatPos.ned.e, !isfinite(boatPos.ned.d) ? 0.f : boatPos.ned.d);
    if (std::isfinite(lastYaw)) {
        navigationArrow_->setPositionAndAngle(boatPosVec3D, lastYaw - 90.f); // сюда лодка
    }

    if (!planeGridType_) {
        m_planeGrid->setCirclePosition(boatPosVec3D);
    }

    if (trackLastData_ && !followSuspended_ && !contactPlacementArmed_ && !missionEditorActive_) {
        retargetFollow(boatPosVec3D);
    }
}

void GraphicsScene3dView::setIsNorth(bool state)
{
    if (isNorth_ == state) {
        return;
    }

    isNorth_ = state;

    if (isNorth_ && m_camera && m_camera->getIsPerspective()) {
        m_camera->resetRotationAngle();
        if (m_axesThumbnailCamera) {
            m_axesThumbnailCamera->resetRotationAngle();
        }

        m_camera->resetZAxis();
        updateProjection();
    }

    QQuickFramebufferObject::update();

    onCameraMoved();
}

void GraphicsScene3dView::setIsUpdateMosaic(bool state)
{
    if (isUpdateMosaic_ == state) {
        return;
    }

    isUpdateMosaic_ = state;

    if (isUpdateMosaic_) {
        dataZoomIndx_ = -1; // force zoom re-sync when enabling layer
        onCameraMoved();
    }
}

void GraphicsScene3dView::setIsUpdateSurface(bool state)
{
    if (isUpdateSurface_ == state) {
        return;
    }

    isUpdateSurface_ = state;
    emit updateSurfaceChanged();

    if (isUpdateSurface_) {
        dataZoomIndx_ = -1; // force zoom re-sync when enabling layer
        onCameraMoved();
    }
}

//---------------------Renderer---------------------------//
GraphicsScene3dView::InFboRenderer::InFboRenderer() :
    QQuickFramebufferObject::Renderer(),
    m_renderer(new GraphicsScene3dRenderer)
{
    m_renderer->initialize();
}

GraphicsScene3dView::InFboRenderer::~InFboRenderer()
{ }

void GraphicsScene3dView::InFboRenderer::render()
{
    m_renderer->render();
}

void GraphicsScene3dView::InFboRenderer::synchronize(QQuickFramebufferObject * fbo)
{
    auto view = qobject_cast<GraphicsScene3dView*>(fbo);

    if (!view) {
        return;
    }

    auto* glContext = QOpenGLContext::currentContext();
    if (!glContext) {
        return;
    }
    auto* glFuncs = glContext->functions();
    if (!glFuncs) {
        return;
    }

    // process textures
    processMapTextures(view);
    processMosaicColorTableTexture(glFuncs, view);
    processMosaicTileTexture      (glFuncs, view);
    processImageTexture(view);
    processSurfaceTexture(view);

    //read from renderer
    view->m_model = m_renderer->m_model;
    view->m_projection = m_renderer->m_projection;
    {
        auto bounds = std::move(m_renderer->contactsRenderImpl_.contactBounds_);
        const qreal k = view->window() ? view->window()->effectiveDevicePixelRatio() : 1.0;
        if (k > 0.0 && !qFuzzyCompare(k, 1.0)) {
            QHash<int, QRectF> logical;
            logical.reserve(bounds.size());
            for (auto it = bounds.begin(); it != bounds.end(); ++it) {
                const QRectF& r = it.value();
                logical.insert(it.key(), QRectF(r.x() / k, r.y() / k, r.width() / k, r.height() / k));
            }
            view->contacts_->contactBounds_ = std::move(logical);
        } else {
            view->contacts_->contactBounds_ = std::move(bounds);
        }
    }
    {
        const QRectF r = m_renderer->compassRectPx_;
        const qreal k = view->window() ? view->window()->effectiveDevicePixelRatio() : 1.0;
        if (r.isEmpty() || !(k > 0.0)) {
            view->compassRect_ = r;
        } else {
            view->compassRect_ = QRectF(r.x() / k, r.y() / k, r.width() / k, r.height() / k);
        }
    }

    // write to renderer
    m_renderer->compassRenderImpl_       = *(dynamic_cast<CoordinateAxes::CoordinateAxesRenderImplementation*>(view->m_coordAxes->m_renderImpl));
    m_renderer->m_planeGridRenderImpl       = *(dynamic_cast<PlaneGrid::PlaneGridRenderImplementation*>(view->m_planeGrid->m_renderImpl));
    m_renderer->m_boatTrackRenderImpl       = *(dynamic_cast<BoatTrack::BoatTrackRenderImplementation*>(view->boatTrack_->m_renderImpl));
    m_renderer->m_bottomTrackRenderImpl     = *(dynamic_cast<BottomTrack::BottomTrackRenderImplementation*>(view->m_bottomTrack->m_renderImpl));
    //m_renderer->isobathsViewRenderImpl_     = *(dynamic_cast<IsobathsView::IsobathsViewRenderImplementation*>(view->isobathsView_->m_renderImpl));
    m_renderer->surfaceViewRenderImpl_      = *(dynamic_cast<SurfaceView::SurfaceViewRenderImplementation*>(view->surfaceView_->m_renderImpl));
    m_renderer->imageViewRenderImpl_        = *(dynamic_cast<ImageView::ImageViewRenderImplementation*>(view->imageView_->m_renderImpl));
    m_renderer->contactsRenderImpl_         = *(dynamic_cast<Contacts::ContactsRenderImplementation*>(view->contacts_->m_renderImpl));
    m_renderer->geoJsonLayerRenderImpl_     = *(dynamic_cast<GeoJsonLayer::GeoJsonLayerRenderImplementation*>(view->geoJsonLayer_->m_renderImpl));
    view->ruler_->rebuildIfNeeded();
    view->missionController_->rebuildIfNeeded();
    m_renderer->missionLayerRenderImpl_     = *(dynamic_cast<MissionLayer::MissionLayerRenderImplementation*>(view->missionLayer_->m_renderImpl));
    view->missionRunController_->rebuildIfNeeded();
    m_renderer->missionRunLayerRenderImpl_  = *(dynamic_cast<MissionLayer::MissionLayerRenderImplementation*>(view->missionRunLayer_->m_renderImpl));
    m_renderer->rulerToolRenderImpl_        = *(dynamic_cast<RulerTool::RulerToolRenderImplementation*>(view->rulerTool_->m_renderImpl));
    // Re-projected BEFORE the copy, for the same reason the ruler is: a frame change this frame
    // must reach the renderer this frame, or the layer lags the camera by one.
    view->usblLayerController_->rebuildIfNeeded();
    m_renderer->usblLayerRenderImpl_        = *(dynamic_cast<UsblLayer::UsblLayerRenderImplementation*>(view->usblLayer_->m_renderImpl));
    m_renderer->m_polygonGroupRenderImpl    = *(dynamic_cast<PolygonGroup::PolygonGroupRenderImplementation*>(view->m_polygonGroup->m_renderImpl));
    m_renderer->m_pointGroupRenderImpl      = *(dynamic_cast<PointGroup::PointGroupRenderImplementation*>(view->m_pointGroup->m_renderImpl));
    m_renderer->navigationArrowRenderImpl_  = *(dynamic_cast<NavigationArrow::NavigationArrowRenderImplementation*>(view->navigationArrow_->m_renderImpl));
    m_renderer->m_viewSize                  = view->size();
    m_renderer->projectionShift_            = view->missionProjectionShift();
    m_renderer->hudRect_                    = view->missionVisibleRect();
    m_renderer->m_camera                    = *view->m_camera;
    m_renderer->m_axesThumbnailCamera       = *view->m_axesThumbnailCamera;
    m_renderer->m_comboSelectionRect        = view->m_comboSelectionRect;
    m_renderer->m_verticalScale             = view->m_verticalScale;
    m_renderer->m_boundingBox               = view->m_bounds;
    m_renderer->m_isSceneBoundingBoxVisible = view->m_isSceneBoundingBoxVisible;
    m_renderer->gridVisibility_             = view->gridVisibility_;
    m_renderer->compass_                    = view->compass_;
    m_renderer->compassPos_                 = view->compassPos_;
    m_renderer->compassSize_                = view->compassSize_;
    m_renderer->scaleBar_                   = view->scaleBar_;
    m_renderer->planeGridType_              = view->planeGridType_;

    m_renderer->compassRenderImpl_.setShadowSettings(view->shadowsEnabled_, view->shadowVector_, view->shadowAmbient_, view->shadowIntensity_, view->shadowHighlight_);
    m_renderer->surfaceViewRenderImpl_.setShadowSettings(view->shadowsEnabled_, view->shadowVector_, view->shadowAmbient_, view->shadowIntensity_, view->shadowHighlight_);
    m_renderer->navigationArrowRenderImpl_.setShadowSettings(view->shadowsEnabled_, view->shadowVector_, view->shadowAmbient_, view->shadowIntensity_, view->shadowHighlight_);
}

QOpenGLFramebufferObject *GraphicsScene3dView::InFboRenderer::createFramebufferObject(const QSize &size)
{
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);

#if defined(Q_OS_ANDROID) || defined(LINUX_ES)
    format.setSamples(0);
    constexpr float scale = 1.0f;
#else
    format.setSamples(4);
    constexpr float scale = 1.0f;
#endif

    QSize scaledSize = (scale == 1.0f) ? size : (size * scale);
    scaledSize.setWidth(std::max(1, scaledSize.width()));
    scaledSize.setHeight(std::max(1, scaledSize.height()));

    return new QOpenGLFramebufferObject(scaledSize, format);
}

void GraphicsScene3dView::InFboRenderer::processMapTextures(GraphicsScene3dView *viewPtr) const
{
    auto& r = m_renderer->mapViewRenderImpl_;

    auto* src = dynamic_cast<MapView::MapViewRenderImplementation*>(viewPtr->mapView_->m_renderImpl);
    r.copyCpuSideFrom(*src);

    auto init = viewPtr->mapView_->takeInitTileTasks();
    r.pendingInit_.reserve(r.pendingInit_.size() + init.size());
    for (auto& itm : init) {
        r.pendingInit_.push_back({ itm.first, std::move(itm.second) });
    }
    auto upd = viewPtr->mapView_->takeUpdateTileTasks();
    r.pendingUpdate_.reserve(r.pendingUpdate_.size() + upd.size());
    for (auto& itm : upd) {
        r.pendingUpdate_.push_back({ itm.first, std::move(itm.second) });
    }
    auto del = viewPtr->mapView_->takeDeleteTileTasks();
    r.pendingDelete_ += del;
}

void GraphicsScene3dView::InFboRenderer::processMosaicColorTableTexture(QOpenGLFunctions* glFuncs, GraphicsScene3dView* viewPtr) const
{
    auto surfacePtr = viewPtr->getSurfaceViewPtr();

    // del
    if (auto cTTDId = surfacePtr->takeMosaicColorTableToDelete(); cTTDId) {
        glFuncs->glDeleteTextures(1, &cTTDId);
        surfacePtr->setMosaicColorTableTextureId(0);
    }

    // add/upd
    auto bytes = surfacePtr->takeMosaicColorTableToAppend();
    if (bytes.empty()) {
        return;
    }

    const GLsizei texWidth = GLsizei(bytes.size() / 4);
    GLint prevUnpack = 4;
    glFuncs->glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevUnpack);
    glFuncs->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    GLuint texId = surfacePtr->getMosaicColorTableTextureId();

    if (!texId) {
        glFuncs->glGenTextures(1, &texId);
        surfacePtr->setMosaicColorTableTextureId(texId);
        glFuncs->glBindTexture(GL_TEXTURE_2D, texId);

        glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glFuncs->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texWidth, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    }
    else {
        glFuncs->glBindTexture(GL_TEXTURE_2D, texId);
        glFuncs->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, texWidth, 1, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    }

    glFuncs->glPixelStorei(GL_UNPACK_ALIGNMENT, prevUnpack);
}

void GraphicsScene3dView::InFboRenderer::processMosaicTileTexture(QOpenGLFunctions* glFuncs, GraphicsScene3dView* viewPtr) const // TODO CHECK
{
    auto surfacePtr = viewPtr->getSurfaceViewPtr();

    // del
    {
        auto tasks = surfacePtr->takeMosaicTileTextureToDelete();
        for (auto it = tasks.cbegin(); it != tasks.cend(); ++it) {
            auto id = *it;
            if (id) {
                glFuncs->glDeleteTextures(1, &id);
            }
        }
    }

    // 2) add/upd
    {
        auto tasks = surfacePtr->takeMosaicTileTextureToAppend();
        if (tasks.isEmpty()) {
            return;
        }

        GLint prevUnpack = 4;
        glFuncs->glGetIntegerv(GL_UNPACK_ALIGNMENT, &prevUnpack);
        glFuncs->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        const GLsizei W = defaultTileSidePixelSize;
        const GLsizei H = defaultTileSidePixelSize;

        for (auto it = tasks.cbegin(); it != tasks.cend(); ++it) {
            const auto& iTask = *it;
            const TileKey& tileId = iTask.first;
            const auto&    data   = iTask.second;

            if (data.empty()) {
                continue;
            }

            // if (!surfacePtr->hasTile(tileId)) { // eсли тайла уже нет
            //     continue;
            // }

            GLuint texId = surfacePtr->getMosaicTextureIdByTileId(tileId);
            if (texId) {
                glFuncs->glBindTexture(GL_TEXTURE_2D, texId);
                glFuncs->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RED, GL_UNSIGNED_BYTE, data.data());
                glFuncs->glGenerateMipmap(GL_TEXTURE_2D);

            }
            else {
                glFuncs->glGenTextures(1, &texId);
                glFuncs->glBindTexture(GL_TEXTURE_2D, texId);

                glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glFuncs->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);


                glFuncs->glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, W, H, 0, GL_RED, GL_UNSIGNED_BYTE, data.data());
                glFuncs->glGenerateMipmap(GL_TEXTURE_2D);

                if (!surfacePtr->trySetMosaicTextureId(tileId, texId)) { // если тайла нет — удаляем текстуру
                    glFuncs->glDeleteTextures(1, &texId);
                }
            }
        }

        glFuncs->glBindTexture(GL_TEXTURE_2D, 0);
        glFuncs->glPixelStorei(GL_UNPACK_ALIGNMENT, prevUnpack);
    }
}

void GraphicsScene3dView::InFboRenderer::processImageTexture(GraphicsScene3dView *viewPtr) const
{
    auto imagePtr = viewPtr->getImageViewPtr();
    auto& task = imagePtr->getTextureTasksRef();

    if (task.isNull())
        return;

    GLuint textureId = viewPtr->getImageViewPtr()->getTextureId();

    if (textureId) {
        glDeleteTextures(1, &textureId);
    }

    glGenTextures(1, &textureId);
    glBindTexture(GL_TEXTURE_2D, textureId);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, viewPtr->getImageViewPtr()->getUseLinearFilter() ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, viewPtr->getImageViewPtr()->getUseLinearFilter() ? GL_LINEAR : GL_NEAREST);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    QImage glImage = task.convertToFormat(QImage::Format_RGBA8888).mirrored();

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, glImage.width(), glImage.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, glImage.bits());

    imagePtr->setTextureId(textureId);

    if (auto* glContext = QOpenGLContext::currentContext()) {
        if (auto* glFuncs = glContext->functions()) {
            glFuncs->glGenerateMipmap(GL_TEXTURE_2D);
        }
    }

    task = QImage();
}

void GraphicsScene3dView::InFboRenderer::processSurfaceTexture(GraphicsScene3dView *viewPtr) const
{
    // init/reinit
    auto surfacePtr = viewPtr->getSurfaceViewPtr();
    auto task = surfacePtr->takeSurfaceColorTableToAppend();

    if (task.empty()) {
        return;
    }

    GLuint textureId = surfacePtr->getSurfaceColorTableTextureId();

    if (textureId) {
        glDeleteTextures(1, &textureId);
    }

    glGenTextures(1, &textureId);
    glBindTexture(GL_TEXTURE_2D, textureId);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, task.size() / 4, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, task.data());

    surfacePtr->setSurfaceColorTableTextureId(textureId);

    // deleting
    auto textureIdtoDel = surfacePtr->takeSurfaceColorTableToDelete();
    if (textureIdtoDel) {
        glDeleteTextures(1, &textureIdtoDel);
    }
}

GraphicsScene3dView::Camera::Camera(GraphicsScene3dView* viewPtr) :
    viewPtr_(viewPtr)
{
    setMapView();

    if (viewPtr_) {
        setDistance(startupCameraHeight_);
    }
}

GraphicsScene3dView::Camera::Camera(qreal pitch,
                                    qreal yaw,
                                    qreal distToFocusPoint,
                                    qreal fov,
                                    qreal sensivity)
    :m_pitch(pitch)
    ,m_yaw(yaw)
    ,m_fov(fov)
    ,m_distToFocusPoint(distToFocusPoint)
    ,distForMapView_(m_distToFocusPoint)
    ,m_sensivity(sensivity)
{
   setIsometricView();
}

float GraphicsScene3dView::Camera::distForMapView() const
{
    return distForMapView_;
}

qreal GraphicsScene3dView::Camera::fov() const
{
    return m_fov;
}

qreal GraphicsScene3dView::Camera::pitch() const
{
    return m_pitch;
}

qreal GraphicsScene3dView::Camera::yaw() const
{
    return m_yaw;
}

QMatrix4x4 GraphicsScene3dView::Camera::viewMatrix() const
{
    return m_view;
}

//void GraphicsScene3dView::Camera::rotate(qreal yaw, qreal pitch)
//{
//    QVector3D viewDir = (m_eye-m_lookAt).normalized();
//    QVector3D right = QVector3D::crossProduct(viewDir,m_up).normalized();
//
//    float cosAngle = QVector3D::dotProduct(viewDir,m_up);
//
//    auto sgn = [](float val){
//        return (float(0) < val) - (val < float(0));
//    };
//
//    if(cosAngle * sgn(pitch) > 0.99f)
//        pitch = 0.0f;
//
//    yaw *= m_sensivity * 65.0f;
//    pitch *= m_sensivity * 65.0f;
//
//    QMatrix4x4 rotationMatrixX;
//    rotationMatrixX.setToIdentity();
//    rotationMatrixX.rotate(yaw,m_up);
//    m_relativeOrbitPos = (rotationMatrixX * QVector4D(m_relativeOrbitPos, 1.0f)).toVector3D();
//
//    QMatrix4x4 rotationMatrixY;
//    rotationMatrixY.setToIdentity();
//    rotationMatrixY.rotate(pitch, right);
//    m_relativeOrbitPos = (rotationMatrixY * QVector4D(m_relativeOrbitPos, 1.0f)).toVector3D();
//
//    updateViewMatrix();
//}

void GraphicsScene3dView::Camera::rotate(const QVector2D& lastMouse, const QVector2D& mousePos)
{
    auto r = (lastMouse - mousePos)*0.2;
    r.setX(qDegreesToRadians(r.x()));
    r.setY(qDegreesToRadians(r.y()));

    m_rotAngle += r;

    const float maxPitchRad = qDegreesToRadians(kMaxPitchDeg);
    if (m_rotAngle.y() > maxPitchRad) {
        m_rotAngle.setY(maxPitchRad);
    }

    tryResetRotateAngle();
    checkRotateAngle();
    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::rotate(const QPointF& prevCenter, const QPointF& currCenter, qreal angleDelta, qreal widgetHeight)
{
    const qreal increaseCoeff{ 1.3 };
    const qreal angleDeltaY = (prevCenter - currCenter).y() / widgetHeight * 90.0;

    m_rotAngle.setX(m_rotAngle.x() - qDegreesToRadians(angleDelta));
    m_rotAngle.setY(m_rotAngle.y() + qDegreesToRadians(angleDeltaY * increaseCoeff));

    const float maxPitchRad = qDegreesToRadians(kMaxPitchDeg);
    if (m_rotAngle.y() > maxPitchRad) {
        m_rotAngle.setY(maxPitchRad);
    }

    tryResetRotateAngle();
    checkRotateAngle();
    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::move(const QVector2D &startPos, const QVector2D &endPos)
{
    QVector4D horizontalAxis{ -1.0f, 0.0f, 0.0f, 0.0f };
    QVector4D verticalAxis{ 0.0f, -1.0f, 0.0f, 0.0f };

    m_deltaOffset = ((horizontalAxis * (float)(endPos.x() - startPos.x()) +
                      verticalAxis * (float)(endPos.y() - startPos.y()))).toVector3D();

    m_lookAt = m_lookAtSave + m_deltaOffset;

    updateCameraParams();
    tryToChangeViewLlaRef();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::resetZAxis()
{
    m_lookAt.setZ(0);

    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::moveZAxis(float z)
{
    float xCamera = -sinf(m_rotAngle.y()) * cosf(-m_rotAngle.x()) * m_distToFocusPoint;
    float yCamera = -sinf(m_rotAngle.y()) * sinf(-m_rotAngle.x()) * m_distToFocusPoint;
    float zCamera = cosf(m_rotAngle.y()) * m_distToFocusPoint;
    float currLookAtHeight = -(m_lookAt.z() + z);
    float currCameraHeight = zCamera + currLookAtHeight;

    if (currCameraHeight > 0) {
        float cathetus = std::sqrt(std::pow(xCamera, 2) + std::pow(yCamera, 2));
        float hypotenuse = std::sqrt(std::pow(cathetus, 2) + std::pow(currCameraHeight, 2));
        distForMapView_ = hypotenuse;
    }
    else {
        distForMapView_ = 0.0f;
    }

    m_lookAt.setZ(m_lookAt.z() + z);

    updateCameraParams();
    updateViewMatrix();
}

//void GraphicsScene3dView::Camera::move(const QVector2D &lastMouse, const QVector2D &mousePos)
//{
//    QVector3D vm = QVector3D(-(qDegreesToRadians(lastMouse.x()) - qDegreesToRadians(mousePos.x())), (qDegreesToRadians(lastMouse.y()) - qDegreesToRadians(mousePos.y())), 0)*(m_fov*0.002);
//
//    m_focusPosition[0] += (vm[1]*cosf(-m_rotAngle.x())*cosf(m_rotAngle.y()) - vm[0]*sinf(-m_rotAngle.x()));
//    m_focusPosition[1] += (vm[1]*sinf(-m_rotAngle.x())*cosf(m_rotAngle.y()) + vm[0]*cosf(-m_rotAngle.x()));
//    m_focusPosition[2] += -vm[1]*sinf(m_rotAngle.y())*sinf(m_rotAngle.y());
//
//    updateViewMatrix();
//}

void GraphicsScene3dView::Camera::zoom(qreal delta)
{
    const float zoomScalePerStep = 1.10f;
    const float stepValue = static_cast<float>(delta);
    if (std::isfinite(stepValue) && std::fabs(stepValue) > 1e-6f) {
        const float stepFactor = std::pow(zoomScalePerStep, -stepValue);
        if (std::isfinite(stepFactor) && stepFactor > 0.0f) {
            m_distToFocusPoint *= stepFactor;
        }
    }
    distForMapView_ = m_distToFocusPoint;

    const float minFocusDist = 2.0f;
    const float maxFocusDist = 100000.0f * 100.0f;
    m_distToFocusPoint = std::clamp(m_distToFocusPoint, minFocusDist, maxFocusDist);
    distForMapView_ = m_distToFocusPoint;

    distToGround_ = std::max(0.0f, std::fabs(-cosf(m_rotAngle.y()) * m_distToFocusPoint));
    const float perspEdge = viewPtr_ ? viewPtr_->perspectiveEdge_ : 5000.0f;
    const bool nextPerspective = resolvePerspectiveByGround(distToGround_, perspEdge, isPerspective_);
    const bool projectionChanged = isPerspective_ != nextPerspective;

    if (projectionChanged) {
        NED lookAtNed(m_lookAt.x(), m_lookAt.y(), 0.0f);
        LLA lookAtLla(&lookAtNed, &viewLlaRef_, isPerspective_);
        if (lookAtLla.isCoordinatesValid() && viewLlaRef_.isInit) {
            NED rebasedNed(&lookAtLla, &viewLlaRef_, nextPerspective);
            if (std::isfinite(rebasedNed.n) && std::isfinite(rebasedNed.e)) {
                m_lookAt.setX(static_cast<float>(rebasedNed.n));
                m_lookAt.setY(static_cast<float>(rebasedNed.e));
            }
        }

        if (viewPtr_) {
            viewPtr_->setNeedToResetStartPos(true);
        }
        m_rotAngle = { 0.0f, 0.0f };
        if (cameraListener_) {
            cameraListener_->resetRotationAngle();
        }
    }

    updateCameraParams();
    updateViewMatrix();

    if (isPerspective_) {
        tryToChangeViewLlaRef();
        updateViewMatrix();
    }

    if (viewPtr_) {
        viewPtr_->updateProjection();
    }
}

void GraphicsScene3dView::Camera::commitMovement()
{
    m_lookAt += m_deltaOffset;
    m_deltaOffset = QVector3D();

    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::focusOnObject(std::weak_ptr<SceneObject> object)
{
    Q_UNUSED(object)
}

void GraphicsScene3dView::Camera::focusOnPosition(const QVector3D &point)
{
    m_lookAt = point;

    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::setDistance(qreal distance)
{
    m_distToFocusPoint = distance;
    distForMapView_ = m_distToFocusPoint;

    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::setIsometricView()
{
    reset();

    m_rotAngle.setX(qDegreesToRadians(135.0f));
    m_rotAngle.setY(qDegreesToRadians(45.0f));

    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::setMapView() {
    reset();

    m_rotAngle.setX(qDegreesToRadians(0.0f));
    m_rotAngle.setY(qDegreesToRadians(0.0f));

    updateViewMatrix();
}

void GraphicsScene3dView::Camera::reset()
{
    m_eye = {0.0f, 0.0f, 20.0f};
    m_lookAt = {0.0f, 0.0f, 0.0f};
    m_relativeOrbitPos = m_eye;

    m_focusedObject.lock() = nullptr;
    m_deltaOffset = {0.0f, 0.0f, 0.0f};
    m_focusPoint = {0.0f, 0.0f, 0.0f};

    m_pitch = 0.f;
    m_yaw = 0.f;
    m_fov = 45.f;
    m_distToFocusPoint = 50.f;
    distForMapView_ = m_distToFocusPoint;

    distToGround_ = 0.0f;
    angleToGround_ = 0.0f;
    isPerspective_ = false;

    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::resetRotationAngle()
{
    m_rotAngle = {0.0f, 0.0f};

    updateCameraParams();
    updateViewMatrix();
}

void GraphicsScene3dView::Camera::updateCameraParams()
{
    if (viewPtr_) { // zoom limit
        const float kMinGroundDist = 10.0f;
        const float kMinCos = 0.01f;
        const float cosPitch = std::fabs(cosf(m_rotAngle.y()));

        distToGround_ = std::max(0.0f, std::fabs(cosPitch * m_distToFocusPoint));
        if (distToGround_ < kMinGroundDist) {
            m_distToFocusPoint = kMinGroundDist / std::max(cosPitch, kMinCos);
            distForMapView_ = m_distToFocusPoint;
            distToGround_ = kMinGroundDist;
        }
    }

    float perspEdge = 5000.f;
    if (viewPtr_) {
        perspEdge = viewPtr_->perspectiveEdge_;
    }

    const bool prevPerspective = isPerspective_;
    isPerspective_ = resolvePerspectiveByGround(distToGround_, perspEdge, prevPerspective);
    if (viewPtr_ && prevPerspective != isPerspective_) {
        emit viewPtr_->cameraPerspectiveChanged(isPerspective_);
        viewPtr_->refreshSceneContentVisible();
    }
}

void GraphicsScene3dView::Camera::tryToChangeViewLlaRef()
{
    if (isPerspective_ && viewPtr_) {
        NED lookAtNed(m_lookAt.x(), m_lookAt.y(), 0.0f);
        LLA lookAtLla(&lookAtNed, &viewLlaRef_, isPerspective_);
        LLARef lookAtLlaRef(lookAtLla);

        float viewDist = map::calculateDistance(lookAtLlaRef, viewLlaRef_);
        float datasetDist = map::calculateDistance(lookAtLlaRef, datasetLlaRef_);

        if (datasetDist < lowDistThreshold_ && getIsFarAwayFromOriginLla()) {
            viewPtr_->setNeedToResetStartPos(true);
            LLA datasetLla(datasetLlaRef_.refLla.latitude, datasetLlaRef_.refLla.longitude, 0.0);
            NED datasetNed(&datasetLla, &viewLlaRef_, isPerspective_);
            m_lookAt -= QVector3D(datasetNed.n, datasetNed.e, 0.0f);
            viewLlaRef_ = datasetLlaRef_;
        }
        else if (viewDist > highDistThreshold_) {
            viewPtr_->setNeedToResetStartPos(true);
            viewLlaRef_ = lookAtLlaRef;
            m_lookAt = QVector3D(0.0f, 0.0f, 0.0f);
        }
    }
    if (viewPtr_) {
        viewPtr_->refreshSceneContentVisible();
    }
}

void GraphicsScene3dView::Camera::updateViewMatrix()
{
    QVector3D cf;
    cf[0] = -sinf(m_rotAngle.y())*cosf(-m_rotAngle.x())*m_distToFocusPoint;
    cf[1] = -sinf(m_rotAngle.y())*sinf(-m_rotAngle.x())*m_distToFocusPoint;
    cf[2] = -cosf(m_rotAngle.y())*m_distToFocusPoint;

    if (!isPerspective_) {
        m_rotAngle = QVector2D();
    }

    QVector3D cu;
    cu[0] = cosf(m_rotAngle.y())*cosf(-m_rotAngle.x());
    cu[1] = cosf(m_rotAngle.y())*sinf(-m_rotAngle.x());
    cu[2] = -sinf(m_rotAngle.y());

    angleToGround_ = 90.f * std::fabs(cu.z());

    QMatrix4x4 view;
    view.lookAt(cf + m_lookAt, m_lookAt, cu.normalized());
    view.scale(1.0f,1.0f,-1.0f);

    m_view = view;
}

void GraphicsScene3dView::Camera::checkRotateAngle()
{
    if (m_rotAngle[1] > M_PI_2)
        m_rotAngle[1] = M_PI_2;
    else if (m_rotAngle[1] < 0.0f)
        m_rotAngle[1] = 0.0f;
}

void GraphicsScene3dView::Camera::tryResetRotateAngle()
{
    bool preIsPersp{ false };
    distToGround_ = std::max(0.0f, std::fabs(-cosf(m_rotAngle.y()) * m_distToFocusPoint));
    float perspEdge = viewPtr_ ? viewPtr_->perspectiveEdge_ : 5000.0f;
    preIsPersp = resolvePerspectiveByGround(distToGround_, perspEdge, isPerspective_);
    bool projectionChanged = isPerspective_ != preIsPersp;
    if (projectionChanged && isPerspective_) {
        m_rotAngle = { 0.0f, 0.0f };
    }
}

float GraphicsScene3dView::Camera::getHeightAboveGround() const
{
    return distToGround_;
}

float GraphicsScene3dView::Camera::getAngleToGround() const
{
    return angleToGround_;
}

bool GraphicsScene3dView::Camera::getIsPerspective() const
{
    return isPerspective_;
}

bool GraphicsScene3dView::Camera::getIsFarAwayFromOriginLla() const
{
    return !isPerspective_ || (viewLlaRef_ != datasetLlaRef_);
}

map::CameraTilt GraphicsScene3dView::Camera::getCameraTilt() const
{
    float xRot = m_rotAngle.x();

    while (xRot >  M_PI) {
        xRot -= 2.f * M_PI;
    }
    while (xRot <= -M_PI) {
        xRot += 2.f * M_PI;
    }

    float deg = qRadiansToDegrees(xRot);

    if (deg > -45.f && deg <= 45.f) {
        return map::CameraTilt::Down;
    }
    else if (deg > 45.f && deg <= 135.f) {
        return map::CameraTilt::Right;
    }
    else if (deg >= -135.f && deg <= -45.f) {
        return map::CameraTilt::Left;
    }
    else {
        return map::CameraTilt::Up;
    }
}

QVector2D GraphicsScene3dView::Camera::getRotAngle() const
{
    return m_rotAngle;
}

void GraphicsScene3dView::Camera::setRotAngle(const QVector2D &val)
{
    m_rotAngle = val;

    // ?
    tryResetRotateAngle();
    checkRotateAngle();
    updateCameraParams();
    updateViewMatrix();
}

qreal GraphicsScene3dView::Camera::distToFocusPoint() const
{
    return m_distToFocusPoint;
}

QString GraphicsScene3dView::InFboRenderer::checkOpenGLError() const {
    GLenum errorCode = glGetError();
    QString retVal;

    if (errorCode != GL_NO_ERROR) {
        switch (errorCode) {
        case GL_INVALID_ENUM:
            retVal = "GL_INVALID_ENUM";
            break;
        case GL_INVALID_VALUE:
            retVal = "GL_INVALID_VALUE";
            break;
        case GL_INVALID_OPERATION:
            retVal = "GL_INVALID_OPERATION";
            break;
        case GL_STACK_OVERFLOW:
            retVal = "GL_STACK_OVERFLOW";
            break;
        case GL_STACK_UNDERFLOW:
            retVal = "GL_STACK_UNDERFLOW";
            break;
        case GL_OUT_OF_MEMORY:
            retVal = "GL_OUT_OF_MEMORY";
            break;
        case GL_INVALID_FRAMEBUFFER_OPERATION:
            retVal = "GL_INVALID_FRAMEBUFFER_OPERATION";
            break;
        default:
            retVal = QString("Unknown error: 0x%1").arg(errorCode, 0, 16);
            break;
        }
    }

    return retVal;
}
