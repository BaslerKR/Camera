// Camera full device panel (playgroundPanelContract 2, #910 Phase 4b).
//
// Thin package composition over the Host-owned standard panel: the
// bridge-aware layout, models and intents live in the linked
// Playground.DevicePanel 1.0 module (DevicePanelAdapter + SinglePanel);
// this file only binds the container's `devicePanel` bridge and the
// package fallback title. Prompts, faults, failures and active
// operations are Host safety-frame surfaces and are never rendered
// here.
import QtQuick
import Playground.DevicePanel 1.0

Item {
    id: root
    objectName: "devicePanelRoot"
    readonly property int playgroundPanelContract: 2

    SinglePanel {
        anchors.fill: parent
        bridge: devicePanel
        fallbackTitle: qsTr("Camera")
    }
}
