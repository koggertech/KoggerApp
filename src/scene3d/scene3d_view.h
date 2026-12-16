#ifndef GRAPHICSSCENE3DVIEW_H
#define GRAPHICSSCENE3DVIEW_H

#include <array>
#include <cstdint>
#include <memory>
#include <QQuickFramebufferObject>
#include <QtMath>
#include <QElapsedTimer>
#include <QRectF>
#include "coordinate_axes.h"
#include "plane_grid.h"
#include "ray_caster.h"
#include "surface_view.h"
#include "image_view.h"
#include "map_view.h"
#include "contacts.h"
#include "usbl_layer.h"
#include "boat_track.h"
#include "bottom_track.h"
#include "polygon_group.h"
#include "point_group.h"
#include "ray.h"
#include "navigation_arrow.h"
//#include "isobaths_view.h"
#include "ruler_tool.h"
#include "geojson_layer.h"
#include "geojson_controller.h"
#include "mission_layer.h"
#include "mission_controller.h"
#include "mission_run_controller.h"
#include "data_processor.h"
#include "animator.h"
#include "smoother.h"


class Dataset;
class GraphicsScene3dRenderer;
class RulerController;
class UsblLayerController;
class QVariantAnimation;
class QTimer;
class GraphicsScene3dView : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(GraphicsScene3dView)
    Q_PROPERTY(QObject* ruler READ ruler CONSTANT)
    Q_PROPERTY(bool geoJsonEnabled READ geoJsonEnabled WRITE setGeoJsonEnabled NOTIFY geoJsonEnabledChanged)
    Q_PROPERTY(QObject* geoJsonController READ geoJsonController CONSTANT)
    Q_PROPERTY(QObject* missionController READ missionController CONSTANT)
    Q_PROPERTY(QObject* missionRunController READ missionRunController CONSTANT)
    Q_PROPERTY(QRectF missionSafeArea READ missionSafeArea WRITE setMissionSafeArea NOTIFY missionSafeAreaChanged)
    Q_PROPERTY(QObject* usblLayer READ usblLayer CONSTANT)
    Q_PROPERTY(bool cameraPerspective READ cameraPerspective NOTIFY cameraPerspectiveChanged)
    Q_PROPERTY(bool updateSurface READ updateSurface NOTIFY updateSurfaceChanged)
    Q_PROPERTY(int dataZoom READ dataZoom NOTIFY sendDataZoom)
    Q_PROPERTY(bool sceneContentVisible READ sceneContentVisible NOTIFY sceneContentVisibleChanged)
    Q_PROPERTY(bool followReturnPending READ followReturnPending NOTIFY followReturnStateChanged)
    Q_PROPERTY(int followReturnSeconds READ followReturnSeconds NOTIFY followReturnStateChanged)
    Q_PROPERTY(int followReturnRemainingMs READ followReturnRemainingMs NOTIFY followReturnStateChanged)
    Q_PROPERTY(double followReturnDeadlineMs READ followReturnDeadlineMs NOTIFY followReturnStateChanged)
    Q_PROPERTY(int syncEpochIndex READ syncEpochIndex NOTIFY syncEpochIndexChanged)
    Q_PROPERTY(bool syncLoupeOverlayVisible READ syncLoupeOverlayVisible NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(int syncLoupeEpochIndex READ syncLoupeEpochIndex NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(float syncLoupeDepthFrom READ syncLoupeDepthFrom NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(float syncLoupeDepthTo READ syncLoupeDepthTo NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(float syncLoupeCenterDepth READ syncLoupeCenterDepth NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(bool syncLoupeFlipY READ syncLoupeFlipY NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(int syncLoupeSize READ syncLoupeSize NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(float verticalScale READ verticalScale NOTIFY verticalScaleChanged)
    Q_PROPERTY(int syncLoupeZoom READ syncLoupeZoom NOTIFY syncLoupeStateChanged)
    Q_PROPERTY(bool syncLoupeZoomAdjusting READ syncLoupeZoomAdjusting NOTIFY syncLoupeStateChanged)

public:
    //Camera
    class Camera
    {
    public:
        explicit Camera(GraphicsScene3dView* viewPtr = nullptr);
        Camera(qreal pitch,
               qreal yaw,
               qreal distToFocusPoint,
               qreal fov,
               qreal sensivity);

        float distForMapView() const;
        qreal distToFocusPoint() const;
        qreal fov() const;
        qreal pitch() const;
        qreal yaw() const;
        QMatrix4x4 viewMatrix() const;

        void setCameraListener(Camera* cameraListener) {
            cameraListener_ = cameraListener;
        };

        //void rotate(qreal yaw, qreal pitch); //TODO! Process this method later
        void rotate(const QVector2D& lastMouse, const QVector2D& mousePos);
        void rotate(const QPointF& prevCenter, const QPointF& currCenter, qreal angleDelta, qreal widgetHeight);
        //void move(const QVector2D& startPos, const QVector2D& endPos);
        void move(const QVector2D &lastMouse, const QVector2D &mousePos);
        void resetZAxis();
        void moveZAxis(float z);
        void zoom(qreal delta);
        void commitMovement();
        void focusOnObject(std::weak_ptr<SceneObject> object);
        void focusOnPosition(const QVector3D& pos);
        void setDistance(qreal distance);
        void setIsometricView();
        void setMapView();
        void reset();
        void resetRotationAngle();

        float getHeightAboveGround() const;
        float getAngleToGround() const;
        bool getIsPerspective() const;
        bool getIsFarAwayFromOriginLla() const;
        map::CameraTilt getCameraTilt() const;

        QVector2D getRotAngle() const;
        void setRotAngle(const QVector2D& val);

    private:
        void updateCameraParams();
        void tryToChangeViewLlaRef();
        void updateViewMatrix();
        void checkRotateAngle();
        void tryResetRotateAngle();

    private:
        friend class GraphicsScene3dView;
        friend class GraphicsScene3dRenderer;
        friend class RulerController;
        friend class UsblLayerController;
        friend class MissionController;
        friend class MissionRunController;

        Camera* cameraListener_ = nullptr;

        QVector3D m_eye = {0.0f, 0.0f, 0.0f};
        QVector3D m_up = {0.0f, 1.0f, 0.0f};
        QVector3D m_lookAt = {0.0f, 0.0f, 0.0f};
        QVector3D m_lookAtSave = {0.0f, 0.0f, 0.0f};
        QVector3D m_relativeOrbitPos = {0.0f, 0.0f, 0.0f};

        QMatrix4x4 m_view;

        std::weak_ptr<SceneObject> m_focusedObject;
        QVector3D m_offset;
        QVector3D m_deltaOffset;
        QVector3D m_focusPoint;

        qreal m_pitch = 0.f;
        qreal m_yaw = 0.f;
        qreal m_fov = 45.f;
        float m_distToFocusPoint = 50.f;
        float distForMapView_ = m_distToFocusPoint;
        qreal m_sensivity = 4.f;
        float distToGround_ = 0.0f;
        float angleToGround_ = 0.0f;
        bool isPerspective_ = false;
        float highDistThreshold_ = 5000.0f;
        float lowDistThreshold_ = highDistThreshold_ * 0.9f;
        QVector2D m_rotAngle;
        GraphicsScene3dView* viewPtr_;
        LLARef datasetLlaRef_;
        LLA yerevanLla = LLA(40.1852f, 44.5149f, 0.0f);
        LLARef viewLlaRef_ = LLARef(yerevanLla);

        // follow smoothing (continuous, critically-damped — см. smoother.h)
        Smoother yawSmoother_;
        Smoother pitchSmoother_;
    };

    //Renderer
    class InFboRenderer : public QQuickFramebufferObject::Renderer
    {
    public:
        InFboRenderer();
        ~InFboRenderer() override;

    protected:
        void render() override;
        void synchronize(QQuickFramebufferObject * fbo) override;
        QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override;

    private:
        friend class GraphicsScene3dView;

        // maps
        void processMapTextures(GraphicsScene3dView* viewPtr) const;
        // mosaic on surface
        void processMosaicColorTableTexture(QOpenGLFunctions* glFuncs, GraphicsScene3dView* viewPtr) const;
        void processMosaicTileTexture      (QOpenGLFunctions* glFuncs, GraphicsScene3dView* viewPtr) const;
        // image
        void processImageTexture(GraphicsScene3dView* viewPtr) const;
        // surface
        void processSurfaceTexture(GraphicsScene3dView* viewPtr) const;

        QString checkOpenGLError() const;

        std::unique_ptr <GraphicsScene3dRenderer> m_renderer;
    };

    enum ActiveMode : uint8_t {
        Idle                                = 0, // not used
        BottomTrackVertexSelectionMode      = 1,
        BottomTrackVertexComboSelectionMode = 2,
        PolygonCreationMode                 = 3,
        MarkCreationMode                    = 4,
        PolygonEditingMode                  = 5,
        BottomTrackSyncPointCreationMode    = 6,
        ShoreCreationMode                   = 7,
        MeasuringRouteCreationMode          = 8
    };

    /**
     * @brief Constructor
     */
    GraphicsScene3dView();

    /**
     * @brief Destructor
     */
    ~GraphicsScene3dView() override;

    /**
     * @brief Creates renderer
     * @return renderer
     */
    Renderer *createRenderer() const override;
    std::shared_ptr<BoatTrack> getBoatTrackPtr() const;
    std::shared_ptr<BottomTrack> bottomTrack() const;
    //std::shared_ptr<IsobathsView> getIsobathsViewPtr() const;
    std::shared_ptr<SurfaceView> getSurfaceViewPtr() const;
    std::shared_ptr<ImageView> getImageViewPtr() const;
    std::shared_ptr<MapView> getMapViewPtr() const;
    std::shared_ptr<Contacts> getContactsPtr() const;
    std::shared_ptr<RulerTool> getRulerToolPtr() const;
    std::shared_ptr<GeoJsonLayer> getGeoJsonLayerPtr() const;
    std::shared_ptr<PointGroup> pointGroup() const;
    std::shared_ptr<PolygonGroup> polygonGroup() const;
    std::shared_ptr<NavigationArrow> getNavigationArrowPtr() const;
    std::weak_ptr <Camera> camera() const;
    float verticalScale() const;
    bool sceneBoundingBoxVisible() const;
    bool cameraPerspective() const;
    bool updateSurface() const;
    int dataZoom() const { return dataZoomIndx_; }
    bool sceneContentVisible() const { return sceneContentVisible_; }
    bool followReturnPending() const;
    int followReturnSeconds() const;
    int followReturnRemainingMs() const;
    double followReturnDeadlineMs() const;
    Dataset* dataset() const;
    void clear(bool cleanMap = false);
    void clearSurfaceViewRender();
    QVector3D calculateIntersectionPoint(const QVector3D &rayOrigin, const QVector3D &rayDirection, float planeZ) const;
    void updateProjection();
    void refreshSceneContentVisible();
    void setNeedToResetStartPos(bool state);
    void forceUpdateDatasetLlaRef();

    // Map-view persistence: raw view frame (viewLlaRef_) + lookAt offset + zoom + orientation.
    bool getMapViewState(LLARef& viewRef, double& lookAtN, double& lookAtE, double& distance, double& yawRad, double& pitchRad) const;
    void restoreMapViewState(const LLARef& viewRef, double lookAtN, double lookAtE, double distance, double yawRad, double pitchRad);

    bool geoJsonEnabled() const;
    QObject* ruler() const;
    QObject* geoJsonController() const;
    QObject* missionController() const;
    QObject* missionRunController() const;
    void setMissionPlan(mission::MissionPlanController* plan);
    void setMissionRun(mission::MissionRunTracker* tracker);
    void setMissionEditorActive(bool active);
    void missionFitInView();
    void missionFocusBounds(const QVector3D& minB, const QVector3D& maxB);
    QRectF missionSafeArea() const { return missionSafeArea_; }
    void setMissionSafeArea(const QRectF& rect);
    QRectF missionVisibleRect() const;
    QObject* usblLayer() const;
    bool syncLoupeOverlayVisible() const;
    int syncLoupeEpochIndex() const;
    float syncLoupeDepthFrom() const;
    float syncLoupeDepthTo() const;
    float syncLoupeCenterDepth() const;
    bool syncLoupeFlipY() const;
    int syncLoupeSize() const;
    int syncLoupeZoom() const;
    bool syncLoupeZoomAdjusting() const;

    Q_INVOKABLE void switchToBottomTrackVertexComboSelectionMode(qreal x, qreal y);
    Q_INVOKABLE void mousePressTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, Qt::Key keyboardKey = Qt::Key::Key_unknown);
    Q_INVOKABLE void mouseMoveTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, Qt::Key keyboardKey = Qt::Key::Key_unknown);
    Q_INVOKABLE void mouseReleaseTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, Qt::Key keyboardKey = Qt::Key::Key_unknown);
    Q_INVOKABLE void cancelPointerInteraction();
    Q_INVOKABLE void mouseWheelTrigger(Qt::MouseButtons mouseButton, qreal x, qreal y, QPointF angleDelta, Qt::Key keyboardKey = Qt::Key::Key_unknown);
    Q_INVOKABLE void pinchTrigger(const QPointF& prevCenter, const QPointF& currCenter, qreal scaleDelta, qreal angleDelta);
    Q_INVOKABLE bool keyPressTrigger(Qt::Key key);
    Q_INVOKABLE void zoomStepTrigger(qreal delta);
    Q_INVOKABLE void panStepTrigger(qreal dx, qreal dy);
    Q_INVOKABLE void zStepTrigger(qreal delta);
    Q_INVOKABLE void resetCameraAngleTrigger();
    Q_INVOKABLE void resetVerticalScale();
    Q_INVOKABLE void forceRefresh();
    Q_INVOKABLE void bottomTrackActionEvent(BottomTrack::ActionEvent actionEvent);
    Q_INVOKABLE void geojsonFinishDrawing();
    Q_INVOKABLE void geojsonFinishDrawingDoubleClick();
    Q_INVOKABLE void geojsonCancelDrawing();
    Q_INVOKABLE void geojsonUndoLastVertex();
    Q_INVOKABLE void geojsonDeleteSelectedFeature();
    Q_INVOKABLE void geojsonFitInView();
    Q_INVOKABLE void setSyncLoupeUiAllowed(bool allowed);
    Q_INVOKABLE void returnToBoatNow();
    Q_INVOKABLE void flyToLastPosition();
    Q_INVOKABLE void zoomButtonAnimated(qreal steps);

    void setTrackLastData(bool state);
    void setTextureIdByTileIndx(const map::TileIndex& tileIndx, GLuint textureId);
    void setGridVisibility(bool state);
    void setUseAngleLocation(bool state);
    void setNavigatorViewLocation(bool state);
    void setSmoothFollow(bool state);

    void setCompassState(bool state);
    void setCompassPos(int val);
    void setCompassSize(int val);
    void setScaleBarState(bool state);
    void setUsblLayerVisible(bool state);
    void setUsblBeaconTrackDots(bool state);
    void setUsblHeadTrackDots(bool state);
    void setShadowsEnabled(bool state);
    void setShadowVectorX(float value);
    void setShadowVectorY(float value);
    void setShadowVectorZ(float value);
    void setShadowIntensity(float value);
    void setShadowAmbient(float value);
    void setShadowHighlight(float value);

    void setPlaneGridType(bool def);

    void setPlaneGridCircleSize(int val);
    void setPlaneGridCircleStep(int val);
    void setPlaneGridCircleAngle(int val);
    void setPlaneGridCircleLabels(bool state);
    void setForceSingleZoomEnabled(bool state);
    void setForceSingleZoomValue(int zoom);
    void setSyncLoupeVisible(bool state);
    void setSyncLoupeSize(int val);
    void setSyncLoupeZoom(int val);
    void setSyncLoupeZoomAdjusting(bool adjusting);
    void setSyncEpochIndex(int epochIndex);
    int syncEpochIndex() const;
    Q_INVOKABLE void clearEpochSync();
    void setEpochSyncEnabled(bool state);
    bool isEpochSyncEnabled() const { return epochSyncEnabled_; }
    void setContactPlacementArmed(bool armed);
    void setGoToPlacementArmed(bool armed);

    void setActiveZeroing(bool state);

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) final;

public Q_SLOTS:
    void setSceneBoundingBoxVisible(bool visible);
    void fitAllInView();
    void setIsometricView();
    void setCameraAngles(qreal yawDeg, qreal pitchDeg);
    void setCancelZoomView();
    void setMapView();
    void setMapViewAnimated();
    void setIdleMode();
    void setVerticalScale(float scale);
    void shiftCameraZAxis(float shift);
    void setBottomTrackVertexSelectionMode();
    void setPolygonCreationMode();
    void setPolygonEditingMode();
    void setDataset(Dataset* dataset);
    void setIsOpeningFile(bool state);
    void onDatasetStateChanged(int state);
    void setDataProcessorPtr(DataProcessor* dataProcessorPtr);
    void addPoints(QVector<QVector3D>, QColor color, float width = 1);
    void setQmlRootObject(QObject* object);
    void setQmlAppEngine(QQmlApplicationEngine* engine);
    void updateMapView();
    void calcVisEpochIndxs();
    void updateViews();
    void setRulerEnabled(bool enabled);
    void setGeoJsonEnabled(bool enabled);
    void onCameraMoved();

    // from DataHorizon
    void onPositionAdded(uint64_t indx);
    void setIsNorth(bool state);
    void setIsUpdateMosaic(bool state);
    void setIsUpdateSurface(bool state);

signals:
    void cameraPerspectiveChanged(bool perspective);
    void updateSurfaceChanged();
    void sendRectRequest(QVector<LLA> rect, bool isPerspective, LLARef viewLlaRef, bool moveUp, map::CameraTilt tiltCam);
    void sendDataRectRequest(float minX, float minY, float maxX, float maxY);
    void sendLlaRef(LLARef viewLlaRef);
    void sendDataZoom(int zoom);
    void sceneContentVisibleChanged();
    void missionSafeAreaChanged();
    void sendMapTextureIdByTileIndx(const map::TileIndex& tileIndx, GLuint textureId);
    void geoJsonEnabledChanged();
    void sendCameraEpIndxs(const QVector<QPair<int, QSet<TileKey>>>& epIndxs);
    void sendVisibleTileKeys(int zoomIndx, const QSet<TileKey>& tileKeys);
    void forceSingleZoomAutoStateChanged(bool active);
    void syncLoupeStateChanged();
    void syncEpochIndexChanged();
    void verticalScaleChanged();
    void followReturnStateChanged();

private:
    void updateBounds();
    void updatePlaneGrid();
    void clearComboSelectionRect();
    void initAutoDistTimer();
    void rebuildGeoJsonLayerIfNeeded();
    QVector3D geojsonToScene(const GeoJsonCoord& c) const;
    GeoJsonCoord sceneToGeojson(const QVector3D& p) const;
    bool pickGeoJsonVertex(qreal x, qreal y, QString& outFeatureId, int& outVertexIndex, QVector3D& outWorld) const;
    bool pickGeoJsonSegmentMidpoint(qreal x, qreal y, QString& outFeatureId, int& outInsertIndex, QVector3D& outWorld) const;
    bool pickGeoJsonFeature(qreal x, qreal y, QString& outFeatureId) const;
    void stopGeoJsonDrag();
    void applyShadowSettingsToSceneRenderObjects();
    void updateForceSingleZoomAutoState();
    void refreshSyncLoupePreview();
    bool tryProjectScreenToPlane(qreal x, qreal y, float planeZ, QVector3D& outPoint) const;
    bool placeContactAt(qreal x, qreal y);
    void zoomAroundScreenAnchor(qreal delta, const QPointF& anchorPos);
    void queueWheelZoom(qreal steps, const QPointF& anchorPos);
    void stepWheelZoom();
    void cancelWheelZoom();
    void stepKeyNudge();
    void cancelKeyNudge();
    void resetHeadingToNorth();
    void notifyManualCameraInteraction();
    void beginFollowReturn();
    void cancelFollowReturn();
    void descendToFirstFix();
    void holdFollowForContact();
    void releaseFollowAfterContact();
    void retargetFollow(const QVector3D& boatPos);
    void snapFollow(const QVector3D& boatPos);
    bool stepFollowRotation(bool instant);
    void stepFollow();
    void stopFollowTick();
    QVector3D followSegmentPoint() const;
    bool followSegmentDone() const;
    QVector3D navigatorLeadOffset() const;
    void cancelCameraPoseAnim();
    void cancelVScaleAnim();

private:
    friend class BottomTrack;
    friend class BoatTrack;
    friend class RulerController;
    friend class UsblLayerController;
    friend class MissionController;
    friend class MissionRunController;

    bool getViewQuadNed(std::array<QPointF, 4>* quad) const;
    std::tuple<float, float, float, float> getFieldViewDim() const;
    std::tuple<float, float, float, float> getFieldViewDim(const QRectF& screenRect) const;
    QPointF missionProjectionShift() const;
    std::shared_ptr<Camera> m_camera;
    std::shared_ptr<Camera> m_axesThumbnailCamera;
    QPointF m_startMousePos = {0.0f, 0.0f};
    QPointF m_lastMousePos = {0.0f, 0.0f};
    std::shared_ptr<RayCaster> m_rayCaster;
    //std::shared_ptr<IsobathsView> isobathsView_;
    std::shared_ptr<SurfaceView> surfaceView_;
    std::shared_ptr<ImageView> imageView_;
    std::shared_ptr<MapView> mapView_;
    std::shared_ptr<Contacts> contacts_;
    std::shared_ptr<RulerTool> rulerTool_;
    std::shared_ptr<GeoJsonLayer> geoJsonLayer_;
    GeoJsonController* geoJsonController_{nullptr};
    std::shared_ptr<MissionLayer> missionLayer_;
    std::shared_ptr<MissionLayer> missionRunLayer_;
    MissionController* missionController_{nullptr};
    MissionRunController* missionRunController_{nullptr};
    bool missionEditorActive_{false};
    bool missionBlockCameraMove_{false};
    QVector2D missionSavedRotAngle_;
    float missionSavedDist_{0.0f};
    QVector3D missionSavedLookAt_;
    QRectF missionSafeArea_;
    bool missionRefitOnSafeArea_{false};
    std::shared_ptr<BoatTrack> boatTrack_;
    std::shared_ptr<BottomTrack> m_bottomTrack;
    std::shared_ptr<PolygonGroup> m_polygonGroup;
    std::shared_ptr<PointGroup> m_pointGroup;
    std::shared_ptr<CoordinateAxes> m_coordAxes;
    std::shared_ptr<PlaneGrid> m_planeGrid;
    std::shared_ptr<SceneObject> m_vertexSynchroCursour;
    std::shared_ptr<NavigationArrow> navigationArrow_;
    std::shared_ptr<UsblLayer> usblLayer_;
    UsblLayerController* usblLayerController_{nullptr};

    QMatrix4x4 m_model;
    QMatrix4x4 m_projection;
    Cube m_bounds;
    ActiveMode m_mode = ActiveMode::BottomTrackVertexSelectionMode;
    ActiveMode lastMode_ = ActiveMode::BottomTrackVertexSelectionMode;
    QRect m_comboSelectionRect = { 0, 0, 0, 0 };
    Ray m_ray;
    bool contactPlacementArmed_ = false;
    float m_verticalScale = 1.0f;
    bool m_isSceneBoundingBoxVisible = true;
    Dataset* datasetPtr_ = nullptr;
    DataProcessor* dataProcessorPtr_ = nullptr;
#if defined (Q_OS_ANDROID) || defined (LINUX_ES)
    static constexpr double mouseThreshold_{ 15.0 };
#else
    static constexpr double mouseThreshold_{ 10.0 };
#endif

    static constexpr float startupCameraHeight_{ 10000000.0f };
    static constexpr float firstFixCameraHeight_{ 500.0f };
    static constexpr float perspectiveEdge_{ 5000.0f };
    static constexpr float nearPlanePersp_{ 1.0f };
    static constexpr float farPlanePersp_{ 20000.0f };
    static constexpr float nearPlaneOrthoCoeff_{ 0.05f };
    static constexpr float farPlaneOrthoCoeff_{ 1.2f };

    bool wasMoved_;
    Qt::MouseButtons wasMovedMouseButton_;
    QObject* qmlRootObject_;
    bool switchedToBottomTrackVertexComboSelectionMode_;
    bool needToResetStartPos_;
    float lastCameraDist_;
    bool trackLastData_;
    bool gridVisibility_;
    bool useAngleLocation_;
    bool navigatorViewLocation_;
    bool smoothFollow_ = true;
    bool isNorth_;
    QTimer* testingTimer_;

    bool compass_;
    int compassPos_;
    int compassSize_;
    bool scaleBar_ = true;
    QRectF compassRect_;
    bool compassPressed_ = false;

    enum AnimCh : std::uint8_t { ChHeading, ChFollow, ChPose, ChVScale };
    Animator animator_;
    Smoother wheelZoomSmoother_;
    QTimer* wheelZoomTimer_ = nullptr;
    qreal wheelZoomResidual_ = 0.0;
    QPointF wheelZoomAnchor_;
    QTimer* keyNudgeTimer_ = nullptr;
    Smoother keyPanXSmoother_;
    Smoother keyPanYSmoother_;
    Smoother keyVScaleSmoother_;
    QPointF keyPanResidual_;
    qreal keyVScaleResidual_ = 0.0;
    bool followSuspended_ = false;
    bool contactFollowPending_ = false;
    bool positionsLive_ = false;
    QTimer* followResumeTimer_ = nullptr;
    QTimer* followTickTimer_ = nullptr;
    QTimer* positionsLiveTimer_ = nullptr;
    QVector3D followReturnStartLookAt_;
    QTimer* followFrameTimer_ = nullptr;
    QElapsedTimer followFixClock_;
    QElapsedTimer followSegClock_;
    QElapsedTimer followNotifyClock_;
    QVector3D followSegFrom_;
    QVector3D followSegTo_;
    float followSegDurS_ = 0.0f;
    float followFixIntervalS_ = -1.0f;
    Smoother followNSmoother_;
    Smoother followESmoother_;
    bool shadowsEnabled_;
    QVector3D shadowVector_;
    float shadowIntensity_;
    float shadowAmbient_;
    float shadowHighlight_;

    bool planeGridType_;
    RulerController* ruler_{nullptr};

    bool geoJsonEnabled_{false};
    bool geoJsonIgnoreNextLeftRelease_{false};
    bool geoJsonDragging_{false};
    bool geoJsonBlockCameraMove_{false};
    QString geoJsonDragFeatureId_;
    int geoJsonDragVertexIndex_{-1};
    float geoJsonDragPlaneZ_{0.0f};
    QElapsedTimer geoJsonLastLeftClickTimer_;
    QPointF geoJsonLastLeftClickPos_{0.0, 0.0};
    bool geoJsonHasLastLeftClick_{false};
    LLARef geoJsonLastViewRef_;
    bool geoJsonLastPerspective_{false};
    bool geoJsonRenderDirty_{true};
    Cube geoJsonBounds_;
    bool forceSingleZoomEnabled_ = true;
    int forceSingleZoomValue_ = 5;
    bool forceSingleZoomSnapPending_ = false;
    bool forceSingleZoomWasActive_ = false;
    bool forceSingleZoomAutoActive_ = false;
    bool isOpeningFile_ = false;
    int datasetState_ = -1;

    int dataZoomIndx_;
    bool sceneContentVisible_ = true;
    bool cameraIsMoveUp_;
    float lastMinX_;
    float lastMaxX_;
    float lastMinY_;
    float lastMaxY_;
    QSet<TileKey> lastVisTileKeys_;

    bool isUpdateMosaic_;
    bool isUpdateSurface_;

    bool syncLoupeVisible_ = false;
    int syncLoupeSize_ = 1;
    int syncLoupeZoom_ = 0;
    bool syncLoupeZoomAdjusting_ = false;
    bool syncLoupeUiAllowed_ = true;
    int syncEpochIndex_ = -1;
    bool epochSyncEnabled_ = true;
    bool syncLoupeOverlayVisible_ = false;
    float syncLoupeDepthFrom_ = 0.0f;
    float syncLoupeDepthTo_ = 0.0f;
    float syncLoupeCenterDepth_ = 0.0f;
    bool syncLoupeFlipY_ = false;

    qreal pinchPanZoomWeight_ = 1.0;
    qreal pinchTiltWeight_ = 0.0;
    qreal pinchRotateWeight_ = 0.0;
    QPointF pinchPanAccumPx_;
    qreal pinchTiltAccumPx_ = 0.0;
    qreal pinchRotateAccumDeg_ = 0.0;
    QElapsedTimer pinchGestureTimer_;
};

#endif // GRAPHICSSCENE3DVIEW_H
