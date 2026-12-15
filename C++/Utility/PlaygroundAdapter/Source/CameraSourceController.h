#pragma once
#include "DeviceRuntime/Contract/AbstractSourceController.h"
#include "Camera.h"
#include "DeviceRuntime/Contract/DeviceConnectionControl.h"
#include "DeviceRuntime/Contract/DeviceImageDiagnostics.h"
#include "DeviceRuntime/Contract/DeviceRuntime.h"
#include "DeviceRuntime/Contract/DeviceParameterControl.h"
#include "DeviceRuntime/Contract/FrameContextClient.h"
#include <condition_variable>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <QString>
#include <QSet>
#include <QThread>
#include <QLoggingCategory>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

class PylonGraphicsFrameStream;
struct PylonImageRejection;
struct PylonRangeRejection;

Q_DECLARE_LOGGING_CATEGORY(cameraSourceDiagnosticLog)

/**
 * @brief Lets a controller wait for SDK callbacks that already copied its registration.
 * @note The camera dispatches a callback outside its registry mutex, so deregistration alone cannot
 *       stop a copy that is about to run. A callback enters the fence before it touches the
 *       controller and leaves it afterwards; closing refuses later entries and waits for the ones
 *       in flight. No lock is held while the callback body runs.
 */
class CameraCallbackFence {
public:
    /** @brief Scope guard of one entry; it is false when the fence is closed. */
    class Entry {
    public:
        explicit Entry(CameraCallbackFence& fence) : _fence(fence), _entered(fence.enter()) {}
        ~Entry() { if (_entered) _fence.leave(); }
        Entry(const Entry&) = delete;
        Entry& operator=(const Entry&) = delete;
        explicit operator bool() const noexcept { return _entered; }
    private:
        CameraCallbackFence& _fence;
        bool _entered;
    };
    /** @brief Refuses new entries and blocks until every entered callback has left. */
    void close() {
        std::unique_lock<std::mutex> lock(_mutex);
        _closed = true;
        _idle.wait(lock, [this] { return _inFlight == 0; });
    }
private:
    bool enter() {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_closed) return false;
        ++_inFlight;
        return true;
    }
    void leave() {
        bool idle = false;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            idle = --_inFlight == 0;
        }
        if (idle) _idle.notify_all();
    }
    std::mutex _mutex;
    std::condition_variable _idle;
    std::size_t _inFlight = 0;
    bool _closed = false;
};

class CameraSourceController : public AbstractSourceController, public IDeviceParameterControl, public IDeviceConnectionControl,
                               public IFrameContextClient {
    Q_OBJECT
    Q_INTERFACES(IDeviceParameterControl IDeviceConnectionControl IFrameContextClient)
public:
    void setFrameContextSource(std::shared_ptr<GraphicsFrameContextSource> source) override;
    using Completion = IDeviceParameterControl::Completion;
    using ChangeListener = IDeviceParameterControl::ChangeListener;
    using TargetsCompletion = IDeviceConnectionControl::TargetsCompletion;
    enum class InitialTargetsPolicy { Cached, WaitForInitialDiscovery };
    /**
     * @brief Maps one startup-discovery wait outcome to the typed target catalog.
     * @note A deadline is `Timeout`, a cancellation is `Unavailable`, a failed scan is
     *       `BackendFailure`, and an authoritative empty catalog stays a successful empty result.
     */
    static DeviceConnectionTargets catalogFromDiscovery(const CameraInitialDiscoveryAwait& awaited);
    /** @brief Copies a cached device list as the typed target catalog. */
    static DeviceConnectionTargets catalogFromDevices(const std::vector<CameraDeviceDescriptor>& devices);
    /**
     * @brief Copies the catalog published so far without waiting for a running startup scan.
     * @note This is the body of `IDeviceRuntime::requestDeviceTargets(Preflight)`.
     */
    static DeviceConnectionTargets preflightCatalog(CameraSystem& system);
    /**
     * @brief Waits for the terminal startup catalog and maps the outcome to the typed result.
     * @note This is the body of `IDeviceRuntime::requestDeviceTargets(Complete)`. Blocks up to
     *       `waitLimit`, so the caller runs it off the runtime owner thread. `cancelled` is polled.
     */
    static DeviceConnectionTargets completeCatalog(
        CameraSystem& system, std::chrono::milliseconds waitLimit, const std::function<bool()>& cancelled);
    CameraSourceController(Camera* camera, IDevicePluginResourceClaims* claims = nullptr,
        std::shared_ptr<IDevicePluginResourceClaim>* claim = nullptr,
        QObject* parent = nullptr, InitialTargetsPolicy initialTargetsPolicy = InitialTargetsPolicy::Cached,
        DeviceImageRejectionSink imageRejectionSink = nullptr,
        DeviceRangeRejectionSink rangeRejectionSink = nullptr);
    ~CameraSourceController() override;

    /** @brief Copies producer counters used by the device statusbar. */
    std::optional<SourceRuntimeDiagnostics> sourceRuntimeDiagnostics(unsigned sourceIndex) const override;
    /** @brief Publishes the connected camera as this connection's one-owned source. */
    std::vector<GraphicsSourceDescriptor> sourceDescriptors() const override;
    void start() override;
    void stop() override;
    bool isGrabbing() const override;
    void setFrameConsumer(FrameConsumer consumer) override;
    bool supports3D() const override;
    /** @brief Copies current remote-device parameters without widget state. */
    DeviceParameterResult parameters(std::vector<DeviceParameterDescriptor>* output);
    /** @brief Reads an exact connection-scoped parameter. */
    DeviceParameterResult readParameter(const DeviceParameterTarget& target);
    /** @brief Validates and writes a typed parameter without changing acquisition. */
    DeviceParameterResult writeParameter(const DeviceParameterTarget& target,
        const DeviceParameterValue& value, std::optional<std::uint64_t> expectedRevision);
    /** @brief Executes a supported command without a synthetic acquisition result. */
    DeviceParameterResult executeParameter(const DeviceParameterTarget& target,
        std::optional<std::uint64_t> expectedRevision);
    /** @brief Admits bounded worker inventory work and drains it before destruction. */
    DeviceParameterResult requestParameters(InventoryCompletion completion) override;
    /** @brief Admits bounded worker observation without blocking the GUI. */
    DeviceParameterResult requestReadParameter(DeviceParameterTarget target, Completion completion) override;
    /** @brief Admits bounded worker mutation with copied targets and values. */
    DeviceParameterResult requestWriteParameter(DeviceParameterTarget target, DeviceParameterValue value,
        std::optional<std::uint64_t> expectedRevision, Completion completion) override;
    /** @brief Admits bounded worker command execution. */
    DeviceParameterResult requestExecuteParameter(DeviceParameterTarget target,
        std::optional<std::uint64_t> expectedRevision, Completion completion) override;
    /** @brief Admits one snapshot-plus-delta subscription for the exact connection. */
    DeviceParameterResult requestParameterChanges(std::string connectionId,
        std::string subscriptionId, ChangeListener delivery) override;
    /** @brief Stops one subscription after its in-flight delivery drains. */
    DeviceParameterResult releaseParameterChanges(std::string connectionId,
        std::string subscriptionId, Completion completion) override;
    /** @brief Declares Single from the observed AcquisitionMode and Live as continuous. */
    DeviceConnectionCapabilities connectionCapabilities() const override;
    /** @brief Waits for startup discovery on the initial target observation, then copies the
     * shared catalog on a bounded worker. */
    DeviceConnectionResult requestConnectionTargets(TargetsCompletion completion) override;
    /** @brief Refreshes the catalog through the existing system discovery authority. */
    DeviceConnectionResult requestDiscover(TargetsCompletion completion) override;
    /** @brief Copies the logical connection; the id is this controller plus its reconnect generation. */
    DeviceConnectionResult requestConnectionState(IDeviceConnectionControl::Completion completion) override;
    /** @brief Connects an exact cached target while disconnected. */
    DeviceConnectionResult requestConnect(std::string targetId, IDeviceConnectionControl::Completion completion) override;
    /** @brief Uses the existing stopped/drained teardown for the exact current connection. */
    DeviceConnectionResult requestDisconnect(std::string connectionId, IDeviceConnectionControl::Completion completion) override;
    /** @brief Writes SingleFrame and completes after its one frame is delivered. */
    DeviceConnectionResult requestSingle(std::string connectionId, IDeviceConnectionControl::Completion completion) override;
    /** @brief Writes Continuous and starts continuous acquisition. */
    DeviceConnectionResult requestLiveStart(std::string connectionId, IDeviceConnectionControl::Completion completion) override;
    /** @brief Stops the exact connection's continuous acquisition without changing AcquisitionMode. */
    DeviceConnectionResult requestLiveStop(std::string connectionId, IDeviceConnectionControl::Completion completion) override;
signals:
    /** @brief Publishes copied discovered labels for queued GUI selector refresh. */
    void deviceCatalogChanged(QStringList names);

private:
    friend class CameraRejectionSamplingTest;
    friend class CameraParameterControlTests;
    struct ParameterSubscription;
    /** @brief Owns accepted worker lifetime independently of the caller's wait. */
    DeviceParameterResult scheduleParameterWork(std::function<void()> work);
    /** @brief Starts the module-owned observer and delivery threads. */
    void startChangeWorker();
    /** @brief Stops both change threads after the last delivery finishes. */
    void stopChangeWorker();
    /** @brief Drains enqueued node names and snapshot requests on the observer thread. */
    void changeWorkerLoop();
    /** @brief Drains queued snapshot/delta messages on the delivery thread. */
    void deliveryWorkerLoop();
    /** @brief Wakes the delivery thread after the observer queued messages. */
    void notifyParameterDelivery();
    /** @brief Re-observes changed nodes and queues snapshot/delta messages. */
    void processParameterChanges(const std::deque<std::string>& names,
        const std::vector<std::string>& snapshotIds);
    /** @brief Ends every subscription with one terminal message. */
    void endParameterSubscriptions(DeviceParameterError error, const std::string& message);
    /** @brief Wakes the change thread for a node name emitted by an SDK callback. */
    void enqueueParameterChange(const std::string& nodeName);
    /** @brief Wakes the change thread with the disconnected terminal state. */
    void enqueueParameterConnectionLost(const std::string& message);
    /** @brief How one full inventory read ended; callers branch on this value and never re-derive it. */
    enum class InventoryObservation {
        Observed,    ///< The output holds a complete copy.
        Cancelled,   ///< The owner is closing or no subscription was left when the read was dropped.
        Unavailable, ///< The camera is disconnected or its feature access failed.
    };
    /** @brief Builds one full inventory copy under the camera feature locks.
     *  @return `Cancelled` is decided inside the read and is never a connection failure, so a caller
     *          that gets it returns without ending or disconnecting any subscription. Subscription
     *          emptiness is not monotonic: a subscription requested after the read was dropped is
     *          unaffected, and the next batch observes its own full snapshot.
     */
    InventoryObservation observeParameterInventory(std::vector<DeviceParameterDescriptor>* output);
    /** @brief Test-only observation points of the change observer; unset in production. */
    enum class ChangeProbe {
        ReadStarted,    ///< A full read holds the camera feature locks and is about to visit nodes.
        ReadCancelled,  ///< A full read was dropped because the owner closed or no subscription was left.
        NameStarting,   ///< One per-name observation is about to run.
        BatchCancelled, ///< A taken batch was dropped between observations.
    };
    /** @brief Calls the test probe, if one is set; never on the frame path. */
    void notifyChangeProbe(const ChangeProbe point) const {
        if (_changeProbe) _changeProbe(point);
    }
    std::function<void(ChangeProbe)> _changeProbe;
    /** @brief Reports whether the owner is closing the observer, reading the flags with acquire order. */
    bool changeWorkerStopped() const noexcept;
    /** @brief Reports whether the observer is stopping or no subscription remains to receive its work. */
    bool changeBatchCancelled();
    /** @brief Nonwaiting emptiness probe for callers that already hold the camera feature locks. */
    bool parameterSubscriptionsEmptyNoWait();
    /** @brief Delivers every queued message; the caller is the delivery thread. */
    void deliverParameterChanges();
    /** @brief Runs lifecycle work on the same bounded workers and delivers it exactly once. */
    DeviceConnectionResult scheduleConnectionWork(std::function<DeviceConnectionResult()> work,
        IDeviceConnectionControl::Completion completion);
    DeviceConnectionResult catalogWork(bool refresh, TargetsCompletion completion,
        bool waitForInitialDiscovery);
    DeviceConnectionResult connectionOutcome(CameraConnectionOutcome outcome, const CameraConnectionState& state,
        std::string failureDetail = {}) const;
    /** @brief Records an applied mode change in the log and structured diagnostics. */
    void reportAcquisitionStart(const CameraAcquisitionStart& start, const char* action);
    /** @brief Maps and samples one observed 2D assembly failure on the producer thread. */
    void reportImageRejection(const PylonImageRejection& evidence);
    /** @brief Maps and samples one observed range assembly failure on the producer thread. */
    void reportRangeRejection(const PylonRangeRejection& evidence);
    /** @brief Selects Single-always or Live first-and-every-100th sampling. */
    void beginRejectionRun(bool single);
    void cancelFrameRun() noexcept;
    /** @brief Matches the parameter target connection id, so one id addresses both capabilities. */
    std::string connectionIdFor(const CameraConnectionState& state) const;
    /** @brief Copies the source descriptors one connection snapshot owns. */
    std::vector<GraphicsSourceDescriptor> ownedSourceDescriptors(const CameraConnectionState& state) const;
    DeviceConnectionState copiedConnectionState(const CameraConnectionState& state) const;
    QSet<QThread*> _parameterWorkers;
    std::atomic<bool> _parameterClosing{false};
    void registerCallbacks();
    /** @brief Releases the held device claim, if any. */
    void releaseClaim();
    void deregisterCallbacks();
    /** @brief Resolves a supported remote node or fills the pre-effect refusal.
     *  @note The returned node is borrowed; resolve and use it only inside Camera::accessFeatures. */
    GenApi::INode* resolveParameterTarget(GenApi::INodeMap& map, std::uint64_t generation,
        const DeviceParameterTarget& target, DeviceParameterResult& refusal) const;
    /** @brief Assigns observed revisions while holding the owning camera/node-map locks. */
    DeviceParameterDescriptor observeParameter(GenApi::INode* node, std::uint64_t generation);
    /** @brief Performs validation, SDK mutation and readback under the owning locks. */
    DeviceParameterResult changeParameter(const DeviceParameterTarget& target,
        const std::optional<DeviceParameterValue>& value, std::optional<std::uint64_t> revision);
    std::string _parameterInstance;
    std::uint64_t _parameterRevision = 0;
    std::uint64_t _observedConnectionGeneration = 0;
    std::map<std::string, DeviceParameterDescriptor> _parameterObservations;
    /** @brief Serializes change observation with API feature work and connection changes. */
    std::mutex _featureObservationMutex;

    std::thread _changeThread;
    std::mutex _changeMutex;
    std::condition_variable _changeCondition;
    /** @brief Written under `_changeMutex` so the wait predicate stays exact; the observer also reads it unlocked. */
    std::atomic<bool> _changeStopping{false};
    bool _connectionLost = false;
    std::string _connectionLostMessage;
    std::deque<std::string> _pendingChangeNames;
    std::vector<std::string> _pendingSnapshotIds;
    std::thread _deliveryThread;
    std::mutex _deliveryStateMutex;
    std::condition_variable _deliveryCondition;
    bool _deliveryStopping = false;
    bool _deliveryPending = false;
    std::mutex _parameterSubscriptionMutex;
    std::map<std::string, std::shared_ptr<ParameterSubscription>> _parameterSubscriptions;
    Camera::CallbackId _nodeCallbackId = 0;
    /** @brief Shared with the registered callbacks so a stale copy never reaches a destroyed controller. */
    std::shared_ptr<CameraCallbackFence> _nodeCallbackFence = std::make_shared<CameraCallbackFence>();
    std::shared_ptr<CameraCallbackFence> _statusCallbackFence = std::make_shared<CameraCallbackFence>();

    Camera* _camera;
    InitialTargetsPolicy _initialTargetsPolicy = InitialTargetsPolicy::Cached;
    IDevicePluginResourceClaims* _claims = nullptr;
    std::shared_ptr<IDevicePluginResourceClaim>* _claim = nullptr;
    QString _claimKey;
    mutable std::mutex _connectionWorkMutex;
    FrameConsumer _frameConsumer;
    std::atomic<bool> _isGrabbing{false};
    std::atomic<uint64_t> _frameSeq{0};

    Camera::CallbackId _statusCallbackId = 0;
    std::unique_ptr<PylonGraphicsFrameStream> _graphicsStream;
    std::shared_ptr<GraphicsFrameContextSource> _contextSource;
    std::atomic<std::uint64_t> _droppedFrames{0};
    std::atomic<std::uint64_t> _refusedFrames{0};
    const DeviceImageRejectionSink _imageRejectionSink = nullptr;
    const DeviceRangeRejectionSink _rangeRejectionSink = nullptr;
    std::array<std::atomic<std::uint64_t>,
        static_cast<std::size_t>(DeviceImageRejection::NoImage) + 1U> _imageRejectionCounts{};
    std::array<std::atomic<std::uint64_t>,
        static_cast<std::size_t>(DeviceRangeRejection::StorageRefused) + 1U> _rangeRejectionCounts{};
    std::atomic<bool> _rejectionRunSingle{false};
};
