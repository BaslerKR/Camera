#ifndef CAMERA_H
#define CAMERA_H

/**
 * @file Camera.h
 * @brief Wrapper for one Basler pylon camera connection, grab loop, and node callbacks.
 *
 * Keeps SDK types inside the Camera submodule and exposes status/grab callback
 * hooks to the host application.
 */

#include <pylon/PylonIncludes.h>
#include <pylon/BaslerUniversalInstantCamera.h>
#include "PylonScene3DProfile.h"
#include <chrono>
#include <thread>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <vector>

using namespace Pylon;
using namespace std;

class CameraSystem;
/** @brief Live producer counters for the Camera device statusbar. */
struct CameraRuntimeDiagnostics {
    bool grabbing = false;
    std::uint64_t delivered = 0;
    std::uint64_t failed = 0;
};
/** @brief The acquisition action that owns AcquisitionMode and its frame count. */
enum class CameraAcquisitionAction { Single, Live };
/** @brief Copies an acquisition start and the AcquisitionMode change it applied. */
struct CameraAcquisitionStart {
    bool started = false;
    std::string reason;
    bool modeChanged = false;
    std::string previousMode;
    std::string currentMode;
};
/** @brief Copies cached Single availability observed from the remote node map. */
struct CameraAcquisitionCapabilities {
    bool singleAvailable = false;
    std::string singleReason;
};
/** @brief Copies a transport-owned target identity independently of feature widgets. */
struct CameraDeviceDescriptor { std::string id; std::string displayName; std::string serial; };
/** @brief Classifies one bounded wait for the terminal startup catalog. */
enum class CameraInitialDiscoveryWait { Published, TimedOut, Cancelled, Failed };
/** @brief Copies the outcome of one bounded terminal-catalog wait. */
struct CameraInitialDiscoveryAwait {
    std::vector<CameraDeviceDescriptor> catalog;
    CameraInitialDiscoveryWait wait = CameraInitialDiscoveryWait::Published;
    std::string error;
};
/** @brief Copies current logical connection identity without querying SDK features. */
struct CameraConnectionState { bool connected = false; std::uint64_t generation = 0; std::string deviceId; std::string displayName; };
/** @brief Distinguishes refused lifecycle admission from actual SDK failure. */
enum class CameraConnectionOutcome { Success, Busy, Conflict, AlreadyConnected, NotFound, Failed };
class Camera : public Pylon::CConfigurationEventHandler,
               public Pylon::CCameraEventHandler
{
    friend class CameraSystem;
    friend class CameraRejectionSamplingTest;

public:
    using CallbackId = size_t;

    explicit Camera(CameraSystem* parent, int allottedNumber=0);
    ~Camera() override;

    enum Status{
        GrabbingStatus,
        ConnectionStatus
    };
    using StatusCallback = std::function<void(Status status, bool on)>;
    /**
     * @brief Registers a callback for camera status transitions.
     * @param cb Callback invoked when grabbing or connection state changes.
     * @return Callback identifier that can be passed to `deregisterStatusCallback()`.
     */
    CallbackId registerStatusCallback(StatusCallback cb);
    /**
     * @brief Removes a previously registered camera status callback.
     * @param id Callback identifier returned by `registerStatusCallback()`.
     * @return `true` if the callback existed and was removed.
     */
    bool deregisterStatusCallback(CallbackId id);
    /**
     * @brief Removes every registered camera status callback.
     */
    void clearStatusCallbacks();

    /**
     * @brief Opens a camera by friendly name or exact identity.
     * @param cameraName Target friendly name, full name, or empty for the first accessible camera.
     * @param errorOut When non-null, cleared on entry and filled with the SDK exception detail on failure.
     */
    bool open(const std::string& cameraName="", std::string* errorOut = nullptr);
    bool isOpened() const;
    void close();
    std::string getConnectedCameraName() const;
    /** @brief Copies the cached targets, or refreshes the catalog when requested. */
    std::vector<CameraDeviceDescriptor> deviceCatalog(bool refresh) const;
    /** @brief Waits for a running startup scan before copying its first published targets. */
    std::vector<CameraDeviceDescriptor> deviceCatalogAfterInitialDiscovery(
        std::chrono::milliseconds waitLimit, const std::function<bool()>& cancellationRequested = {}) const;
    /** @brief Waits for the terminal startup catalog and reports a typed result, timeout included. */
    CameraInitialDiscoveryAwait awaitInitialDiscoveryForTarget(
        std::chrono::milliseconds waitLimit, const std::function<bool()>& cancellationRequested = {}) const;
    /** @brief Wakes a target observer when this session's controller is closing. */
    void wakeInitialDiscoveryWaiters() const;
    /** @brief Copies the device serial for one exact target, or an empty string when absent. */
    std::string deviceSerialNumber(const std::string& deviceId) const;
    /** @brief Copies logical connection state and its reconnect generation. */
    CameraConnectionState connectionState() const;
    /**
     * @brief Admits exact target connect/disconnect without waiting or silently switching a live connection.
     * @param errorOut When non-null, cleared on entry and filled with the SDK exception detail on failure.
     */
    CameraConnectionOutcome controlConnection(bool connect, const std::string& deviceId, std::uint64_t expectedGeneration,
        CameraConnectionState* result, std::string* errorOut = nullptr);

    using GrabCallback = std::function<void(const CPylonImage&, size_t frame)>;
    /** @brief Receives the delivered frame count after one grab worker ends. */
    using GrabFinished = std::function<void(std::size_t delivered)>;
    /**
     * @brief Registers a callback for 2D grab results.
     * @param cb Callback invoked for every successfully grabbed 2D frame.
     * @return Callback identifier that can be passed to `deregisterGrabCallback()`.
     */
    CallbackId registerGrabCallback(GrabCallback cb);
    /**
     * @brief Removes a previously registered 2D grab callback.
     * @param id Callback identifier returned by `registerGrabCallback()`.
     * @return `true` if the callback existed and was removed.
     */
    bool deregisterGrabCallback(CallbackId id);
    /**
     * @brief Removes every registered 2D grab callback.
     */
    void clearGrabCallbacks();

    using Grab3DCallback = std::function<void(const Pylon::CPylonDataContainer&, size_t frame)>;
    /**
     * @brief Registers a callback for 3D grab results.
     * @param cb Callback invoked for every successfully grabbed 3D container.
     * @return Callback identifier that can be passed to `deregisterGrab3DCallback()`.
     */
    CallbackId registerGrab3DCallback(Grab3DCallback cb);
    /**
     * @brief Removes a previously registered 3D grab callback.
     * @param id Callback identifier returned by `registerGrab3DCallback()`.
     * @return `true` if the callback existed and was removed.
     */
    bool deregisterGrab3DCallback(CallbackId id);
    /**
     * @brief Removes every registered 3D grab callback.
     */
    void clearGrab3DCallbacks();

    /**
     * @brief Writes AcquisitionMode for the requested action and starts its native acquisition.
     * @param action Single writes `SingleFrame` and targets one frame; Live writes `Continuous`.
     * @return The applied or refused start, including the previous/current mode when changed.
     * @note Only AcquisitionMode is written; trigger and other user settings stay untouched.
     */
    CameraAcquisitionStart startAcquisition(CameraAcquisitionAction action);
    /**
     * @brief Starts the action and reports its grabbed frame count when the grab worker ends.
     * @param finished Called once on the grab worker with the delivered count; may be empty.
     * @note A refused start does not call @p finished.
     */
    CameraAcquisitionStart startAcquisition(CameraAcquisitionAction action, GrabFinished finished);
    /** @brief Copies cached Single availability without an SDK wait. */
    [[nodiscard]] CameraAcquisitionCapabilities acquisitionCapabilities() const;
    /** @brief Refreshes the cached Single availability through the existing feature admission. */
    void refreshAcquisitionCapabilities();
    /** Requests stop and joins the frame-receive worker. */
    void stop();
    /** Requests worker stop without joining the caller. */
    void requestStop();
    /** @brief Returns live producer counters for the device statusbar. */
    [[nodiscard]] CameraRuntimeDiagnostics runtimeDiagnostics() const noexcept;

    std::vector<std::string> getUpdatedCameraList() const;
    std::vector<std::string> getCachedCameraList() const;
    GenApi::INodeMap& getNodeMap();
    /** @brief Runs short feature work under owning locks; a busy output selects nonwaiting admission.
     *  @note Without a busy output, worker callers retain serialized waiting behavior.
     */
    bool accessFeatures(const std::function<void(GenApi::INodeMap&, std::uint64_t)>& operation,
        bool* busy = nullptr);
    [[nodiscard]] PylonScene3DProfile scene3DProfile() const;

    using NodeCallback = std::function<void(const std::string& nodeName)>;
    /**
     * @brief Registers a callback for node updates emitted by camera events.
     * @param cb Callback invoked with the node name when a camera node changes.
     * @return Callback identifier that can be passed to `deregisterNodeUpdatedCallback()`.
     */
    CallbackId registerNodeUpdatedCallback(NodeCallback cb);
    /**
     * @brief Removes a previously registered node update callback.
     * @param id Callback identifier returned by `registerNodeUpdatedCallback()`.
     * @return `true` if the callback existed and was removed.
     */
    bool deregisterNodeUpdatedCallback(CallbackId id);
    /**
     * @brief Removes every registered node update callback.
     */
    void clearNodeUpdatedCallbacks();
    /** @brief Publishes a root invalidation after external feature work releases SDK locks. */
    void notifyFeaturesChanged();

private:
    enum class StreamKind
    {
        Image2D,
        MultiPart3D
    };

    CameraSystem *_system;
    mutable std::mutex _connectionStateMutex;
    std::string _connectedCameraName;
    std::string _connectedDeviceId;
    /** @brief Shares SDK setup behind the existing lifecycle lock. */
    bool openLocked(const std::string& cameraName, bool exactIdentity = false, std::string* errorOut = nullptr);
    /** @brief Shares SDK teardown and reports failure behind the existing lifecycle lock. */
    bool closeLocked(std::string* errorOut = nullptr);
    /** @brief Stops acquisition without re-observing features; the caller holds the lifecycle lock. */
    void stopLocked();
    int _allottedNumber = 0;

    std::thread _thread;
    std::atomic<bool> _isRunning=false;
    std::atomic<bool> _deviceAvailable=false;
    std::atomic<std::uint64_t> _connectionGeneration{0};
    std::mutex _featureLifecycleMutex;

    std::mutex _statusMutex;
    std::unordered_map<size_t, StatusCallback> _statusObservers;
    std::atomic<size_t> _nextStatusObserverId{1};

    std::mutex _grabCallbackMutex;
    std::unordered_map<size_t, GrabCallback> _grabCallbacks;
    std::atomic<size_t> _nextGrabCallbackId{1};

    std::mutex _grab3DCallbackMutex;
    std::unordered_map<size_t, Grab3DCallback> _grab3DCallbacks;
    std::atomic<size_t> _nextGrab3DCallbackId{1};

    std::mutex _nodeCallbackMutex;
    std::unordered_map<size_t, NodeCallback> _nodeCallbacks;
    std::atomic<size_t> _nextNodeCallbackId{1};

    std::atomic<size_t> _frameSeq{0};
    std::atomic<size_t> _frameTarget{0};
    std::atomic<size_t> _grabErrorCount{0};
    std::atomic<std::uint64_t> _runDelivered{0};
    std::atomic<std::uint64_t> _runFailed{0};
    std::atomic<StreamKind> _streamKind{StreamKind::Image2D};
    std::vector<std::string> _registeredNodeEventNames;
    mutable std::mutex _scene3DProfileMutex;
    PylonScene3DProfile _scene3DProfile;
    mutable std::mutex _acquisitionCapabilitiesMutex;
    CameraAcquisitionCapabilities _acquisitionCapabilities{
        false, "The camera connection has not observed AcquisitionMode yet."};

    /**
     * @brief Arms pylon acquisition after the caller has applied AcquisitionMode.
     * @param frames Number of frames to deliver, or zero for continuous mode.
     * @param finished Called once on the grab worker with the delivered count.
     * @return `true` when the grab worker started.
     */
    bool grab(size_t frames, GrabFinished finished);
    /** @brief Writes AcquisitionMode and refreshes the cached Single availability. */
    bool writeAcquisitionMode(const std::string& desired, std::string* previous,
        std::string* current, std::string* reason);
    /** @brief Observes AcquisitionMode's SingleFrame capability on one node map. */
    CameraAcquisitionCapabilities observeAcquisitionCapabilities(GenApi::INodeMap& nodeMap) const;
    /** @brief Stores one copied capability snapshot. */
    void setAcquisitionCapabilities(CameraAcquisitionCapabilities capabilities);
    /** @brief Reports a disconnected lifetime instead of a stale capability. */
    void resetAcquisitionCapabilities(const std::string& reason);

    /** @brief Exposes the SDK's recursive lifecycle lock to this owning wrapper. */
    class LockedCamera final : public CBaslerUniversalInstantCamera {
    public:
        using Pylon::CInstantCamera::GetLock;
    };
    LockedCamera _currentCamera;

    void configureStreamForConnectedCamera();
    void configureBlazeStream(GenApi::INodeMap& nodeMap);
    void configureStereoAceStream(GenApi::INodeMap& nodeMap);
    void configureStereoMiniStream(GenApi::INodeMap& nodeMap);
    void markOpened(Pylon::CInstantCamera& camera);
    void registerNodeEventHandlers();
    void clearNodeEventHandlers();


protected:
    // Pylon::CConfigurationEventHandler functions
    void OnAttached(Pylon::CInstantCamera& camera) override;
    void OnDetached(Pylon::CInstantCamera& camera) override;
    void OnDestroyed(Pylon::CInstantCamera& camera) override;
    void OnOpened(Pylon::CInstantCamera& camera) override;
    void OnClosed(Pylon::CInstantCamera& camera) override;
    void OnGrabStarted(Pylon::CInstantCamera& camera) override;
    void OnGrabStopped(Pylon::CInstantCamera& camera) override;
    void OnGrabError(Pylon::CInstantCamera& camera, const char* errorMessage) override;
    void OnCameraDeviceRemoved(Pylon::CInstantCamera& camera) override;

    // Pylon::CCameraEventHandler function
    void OnCameraEvent(Pylon::CInstantCamera& camera, intptr_t userProvidedId, GenApi::INode* pNode) override;

};

#endif // CAMERA_H
