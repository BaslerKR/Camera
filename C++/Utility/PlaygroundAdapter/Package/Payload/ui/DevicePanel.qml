// Camera full device panel (playgroundPanelContract 2, #910 Phase 4a).
//
// Package-owned QML composed from the Host-linked Playground.UI module
// (L1 controls + L3 FeatureTree/GlyphActionRow): package title, target
// picker with the rediscover -> connect -> Single -> Live/Stop glyph
// strip, the optional connection root label, scope tabs when the model
// publishes more than one scope, the feature tree over
// devicePanel.featureModel(scope), declared module actions and the
// bottom counter status bar. Every value and intent crosses only the
// Host `devicePanel` bridge with its rendered tokens; nothing is
// written back optimistically. Prompts, faults, failures and active
// operations are Host safety-frame surfaces and are never rendered
// here. Theme comes from Playground.UI Theme, not the bridge theme copy.
import QtQuick
import QtQuick.Controls.Basic as Controls
import QtQuick.Layouts
import Playground.UI 1.0 as Ui

Item {
    id: root
    objectName: "devicePanelRoot"
    readonly property int playgroundPanelContract: 2

    readonly property var controls: devicePanel.controls ? devicePanel.controls : ({})
    readonly property var actionsMap: devicePanel.actions ? devicePanel.actions : ({})
    readonly property var observationsMap: devicePanel.observations ? devicePanel.observations : ({})
    readonly property var scopesList: devicePanel.scopes ? devicePanel.scopes : []
    readonly property bool connected: devicePanel.connected === true
    readonly property bool busy: devicePanel.busy === true
    readonly property bool isLive: root.controls.live === true
    readonly property string controlsToken: root.controls.token !== undefined
        && root.controls.token !== null ? String(root.controls.token) : ""
    readonly property string selectedTargetId: devicePanel.selectedTargetId
        ? String(devicePanel.selectedTargetId) : ""
    readonly property string selectedConnectionId: devicePanel.selectedConnectionId
        ? String(devicePanel.selectedConnectionId) : ""

    // --- scope state (per-scope search/favorites stay plugin view state) ---

    property string currentScope: devicePanel.selectedScope
        ? String(devicePanel.selectedScope) : ""
    property var searchByScope: ({})
    property var favoritesOnlyByScope: ({})
    property string searchQuery: ""
    property bool favoritesOnly: false

    readonly property var scopeTabModel: {
        var tabs = [];
        for (var i = 0; i < root.scopesList.length; i++) {
            var scope = root.scopesList[i];
            tabs.push({ "text": String(scope.name || ""), "value": String(scope.name || "") });
        }
        return tabs;
    }
    readonly property string currentScopeNote: {
        for (var i = 0; i < root.scopesList.length; i++) {
            if (String(root.scopesList[i].name || "") === root.currentScope)
                return root.scopesList[i].note ? String(root.scopesList[i].note) : "";
        }
        return "";
    }
    readonly property var currentFilterModel: {
        // Referencing the notified scope properties makes this binding
        // re-evaluate when the Host publishes a new scope set.
        var scopesNow = root.scopesList;
        var selectedNow = devicePanel.selectedScope;
        return root.currentScope !== "" ? devicePanel.featureModel(root.currentScope) : null;
    }
    readonly property string connectionRootLabel: {
        if (root.controls.showConnectionRoot !== true)
            return "";
        var connections = root.controls.connections ? root.controls.connections : [];
        for (var i = 0; i < connections.length; i++) {
            if (String(connections[i].id || "") === root.selectedConnectionId
                    && connections[i].label !== undefined && connections[i].label !== null
                    && String(connections[i].label) !== "")
                return String(connections[i].label);
        }
        return root.selectedConnectionId;
    }

    function syncScopeViewState() {
        if (root.currentScope === "")
            return;
        root.searchQuery = root.searchByScope[root.currentScope] !== undefined
            ? String(root.searchByScope[root.currentScope]) : "";
        root.favoritesOnly = root.favoritesOnlyByScope[root.currentScope] === true;
        featureTree.applyFilter();
    }

    function selectScope(scope) {
        if (scope === "" || scope === root.currentScope)
            return;
        root.searchByScope[root.currentScope] = root.searchQuery;
        root.favoritesOnlyByScope[root.currentScope] = root.favoritesOnly;
        root.currentScope = scope;
        root.syncScopeViewState();
    }

    onCurrentScopeChanged: root.syncScopeViewState()

    // Follow the Host-selected scope until the user picks a tab; a scope
    // that leaves the model falls back to the first published scope.
    Connections {
        target: devicePanel
        function onScopesChanged() {
            var names = [];
            for (var i = 0; i < root.scopesList.length; i++)
                names.push(String(root.scopesList[i].name || ""));
            if (names.length === 0) {
                root.currentScope = "";
                return;
            }
            if (names.indexOf(root.currentScope) < 0) {
                var selected = devicePanel.selectedScope
                    ? String(devicePanel.selectedScope) : "";
                root.currentScope = names.indexOf(selected) >= 0 ? selected : names[0];
                root.syncScopeViewState();
            }
        }
        function onControlsChanged() { root.refreshHeader(); }
        function onActionsChanged() { root.rebuildDeclaredActions(); }
    }

    // --- header glyph strip (L3 GlyphActionRow over a caller ListModel) ---

    ListModel {
        id: headerActionsModel

        ListElement {
            actionId: "rediscover"
            icon: "refresh"
            enabled: true
            checked: false
            checkable: false
            toolTip: "Re-discover devices"
            actionObjectName: "devicePanelRediscover"
        }
        ListElement {
            actionId: "connect"
            icon: "disconnected"
            enabled: true
            checked: false
            checkable: true
            toolTip: "Connect"
            actionObjectName: "devicePanelConnect"
        }
        ListElement {
            actionId: "single"
            icon: "camera"
            enabled: false
            checked: false
            checkable: false
            toolTip: "Single grab"
            actionObjectName: "devicePanelSingle"
        }
        ListElement {
            actionId: "live"
            icon: "cameras"
            enabled: false
            checked: false
            checkable: true
            toolTip: "Start Live"
            actionObjectName: "devicePanelLive"
        }
    }

    function setHeaderAction(actionId, icon, enabled, checked, toolTip) {
        for (var i = 0; i < headerActionsModel.count; i++) {
            if (headerActionsModel.get(i).actionId === actionId) {
                headerActionsModel.setProperty(i, "icon", icon);
                headerActionsModel.setProperty(i, "enabled", enabled);
                headerActionsModel.setProperty(i, "checked", checked);
                headerActionsModel.setProperty(i, "toolTip", toolTip);
                return;
            }
        }
    }

    function refreshHeader() {
        setHeaderAction("rediscover", "refresh", root.controls.canDiscover === true,
                        false, "Re-discover devices");
        setHeaderAction("connect", root.connected ? "connect" : "disconnected",
                        root.connected ? root.controls.canDisconnect === true
                                       : root.controls.canConnect === true,
                        root.connected, root.connected ? "Disconnect" : "Connect");
        setHeaderAction("single", "camera", root.controls.canSingle === true, false,
                        root.controls.canSingle === true ? "Single grab"
                            : "Single unavailable");
        setHeaderAction("live", root.isLive ? "stop" : "cameras",
                        root.isLive ? root.controls.canStop === true
                                    : root.controls.canStart === true,
                        root.isLive, root.isLive ? "Stop Live"
                            : (root.controls.canStart === true ? "Start Live"
                                                               : "Live unavailable"));
    }

    function triggerHeader(id) {
        var token = root.controlsToken;
        if (token === "")
            return;
        var identity = root.selectedConnectionId !== ""
            ? root.selectedConnectionId : root.selectedTargetId;
        if (id === "rediscover")
            devicePanel.request("discover", token, root.selectedTargetId);
        else if (id === "connect")
            devicePanel.request(root.connected ? "disconnect" : "connect", token,
                                root.connected ? identity : root.selectedTargetId);
        else if (id === "single")
            devicePanel.request("single", token, identity);
        else if (id === "live")
            devicePanel.request(root.isLive ? "stop" : "start", token, identity);
    }

    // --- declared module actions (GlyphActionRow over the actions map) ---

    ListModel {
        id: declaredActionsModel
    }

    function rebuildDeclaredActions() {
        var entries = [];
        var ids = Object.keys(root.actionsMap);
        for (var i = 0; i < ids.length; i++)
            entries.push(root.actionsMap[ids[i]]);
        entries.sort(function (a, b) {
            var groupA = String(a.group || "");
            var groupB = String(b.group || "");
            if (groupA !== groupB)
                return groupA < groupB ? -1 : 1;
            var orderA = Number(a.order || 0);
            var orderB = Number(b.order || 0);
            if (orderA !== orderB)
                return orderA < orderB ? -1 : 1;
            var idA = String(a.id || "");
            var idB = String(b.id || "");
            return idA < idB ? -1 : (idA > idB ? 1 : 0);
        });
        declaredActionsModel.clear();
        for (var j = 0; j < entries.length; j++) {
            var entry = entries[j];
            declaredActionsModel.append({
                "actionId": String(entry.id || ""),
                "icon": entry.icon ? String(entry.icon) : "",
                "enabled": entry.enabled === true,
                "checked": entry.checked === true,
                "checkable": entry.isSwitch === true,
                "toolTip": entry.label ? String(entry.label) : String(entry.id || ""),
                "actionObjectName": "devicePanelAction-" + String(entry.id || "")
            });
        }
    }

    function triggerDeclaredAction(actionId) {
        var entry = root.actionsMap[actionId];
        if (!entry || entry.token === undefined || entry.token === null)
            return;
        var token = String(entry.token);
        if (entry.isSwitch === true)
            devicePanel.invokeSwitchAction(actionId, token);
        else
            devicePanel.invokeAction(actionId, token);
    }

    // --- exact integer string arithmetic for step intents ---

    function _magnitude(value) {
        var text = String(value).replace(/^0+(?=\d)/, "");
        return text === "" ? "0" : text;
    }

    function _compareMagnitude(a, b) {
        if (a.length !== b.length)
            return a.length < b.length ? -1 : 1;
        if (a === b)
            return 0;
        return a < b ? -1 : 1;
    }

    function _addMagnitude(a, b) {
        var result = "";
        var carry = 0;
        var i = a.length - 1;
        var j = b.length - 1;
        while (i >= 0 || j >= 0 || carry > 0) {
            var sum = carry
                + (i >= 0 ? a.charCodeAt(i) - 48 : 0)
                + (j >= 0 ? b.charCodeAt(j) - 48 : 0);
            result = String(sum % 10) + result;
            carry = Math.floor(sum / 10);
            i--;
            j--;
        }
        return _magnitude(result);
    }

    function _subtractMagnitude(a, b) {
        // Requires a >= b by magnitude comparison.
        var result = "";
        var borrow = 0;
        var j = b.length - 1;
        for (var i = a.length - 1; i >= 0; i--) {
            var top = a.charCodeAt(i) - 48 - borrow;
            var bottom = j >= 0 ? b.charCodeAt(j) - 48 : 0;
            if (top < bottom) {
                top += 10;
                borrow = 1;
            } else {
                borrow = 0;
            }
            result = String(top - bottom) + result;
            j--;
        }
        return _magnitude(result);
    }

    function addIntegerText(valueText, deltaText) {
        var aNegative = String(valueText).charAt(0) === "-";
        var bNegative = String(deltaText).charAt(0) === "-";
        var a = _magnitude(aNegative ? String(valueText).slice(1) : String(valueText));
        var b = _magnitude(bNegative ? String(deltaText).slice(1) : String(deltaText));
        var result;
        var negative;
        if (aNegative === bNegative) {
            result = _addMagnitude(a, b);
            negative = aNegative;
        } else if (_compareMagnitude(a, b) >= 0) {
            result = _subtractMagnitude(a, b);
            negative = aNegative;
        } else {
            result = _subtractMagnitude(b, a);
            negative = bNegative;
        }
        if (result === "0")
            negative = false;
        return (negative ? "-" : "") + result;
    }

    // --- observations (read-only strip; never lifecycle state) ---

    readonly property var observationEntries: {
        var entries = [];
        var ids = Object.keys(root.observationsMap).sort();
        for (var i = 0; i < ids.length; i++) {
            var entry = root.observationsMap[ids[i]];
            if (entry && entry.placement !== "action_state")
                entries.push(entry);
        }
        return entries;
    }

    function observationValueText(entry) {
        if (!entry || entry.available !== true || entry.value === undefined
                || entry.value === null)
            return qsTr("Unknown");
        var text;
        if (entry.kind === "boolean")
            text = entry.value === true ? qsTr("On") : qsTr("Off");
        else
            text = String(entry.value);
        if (entry.unit)
            text += " " + String(entry.unit);
        return text;
    }

    function observationRole(entry) {
        var tone = entry && entry.tone ? String(entry.tone) : "neutral";
        if (tone === "positive" || tone === "active" || tone === "attention")
            return tone;
        return "neutral";
    }

    // --- status bar counters (PanelStatusAdapter rules; no operation text:
    // active operations belong to the Host safety frame) ---

    readonly property var statusMetrics: {
        var list = [];
        var delivered = Number(root.controls.delivered || 0);
        var dropped = Number(root.controls.drops !== undefined
            && root.controls.drops !== null ? root.controls.drops
            : (root.controls.dropped || 0));
        var failed = Number(root.controls.failed || 0);
        if (root.isLive && delivered > 0)
            list.push({ "role": "positive", "text": String(delivered),
                        "label": qsTr("Delivered"), "allowDotOnly": false });
        if (root.isLive && dropped > 0)
            list.push({ "role": "attention", "text": String(dropped),
                        "label": qsTr("Dropped"), "allowDotOnly": false });
        if (failed > 0)
            list.push({ "role": "error", "text": String(failed),
                        "label": qsTr("Failed"), "allowDotOnly": true });
        return list;
    }
    readonly property string statusDescription: {
        var parts = [];
        var delivered = Number(root.controls.delivered || 0);
        var dropped = Number(root.controls.drops !== undefined
            && root.controls.drops !== null ? root.controls.drops
            : (root.controls.dropped || 0));
        var failed = Number(root.controls.failed || 0);
        if (root.isLive) {
            parts.push(qsTr("Delivered") + ": " + String(delivered));
            parts.push(qsTr("Dropped") + ": " + String(dropped));
        }
        if (failed > 0)
            parts.push(qsTr("Failed") + ": " + String(failed));
        return parts.join(" · ");
    }

    Component.onCompleted: {
        root.refreshHeader();
        root.rebuildDeclaredActions();
        if (devicePanel.selectedScope && root.currentScope === "")
            root.currentScope = String(devicePanel.selectedScope);
        root.syncScopeViewState();
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Ui.Theme.metrics["SPACE_ROW"]

        Ui.Label {
            objectName: "devicePanelTitle"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 28
            text: root.controls.package ? String(root.controls.package) : qsTr("Camera")
            sizeRole: "title"
            emphasis: true
            elide: Text.ElideRight
            maximumLineCount: 1
            verticalAlignment: Text.AlignVCenter
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 28
            spacing: Ui.Theme.metrics["SPACE_TIGHT"]

            Ui.ComboBox {
                id: targetSelector
                objectName: "devicePanelTargetSelector"
                Layout.fillWidth: true
                Layout.minimumWidth: 80
                Layout.alignment: Qt.AlignVCenter
                model: root.controls.targets ? root.controls.targets : []
                textRole: "label"
                valueRole: "id"
                currentIdentity: root.selectedTargetId
                enabled: !root.busy && (root.controls.targets
                    ? root.controls.targets.length > 0 : false)
                Accessible.name: qsTr("Device")
                Controls.ToolTip.text: currentText
                Controls.ToolTip.visible: hovered && currentText !== ""
                onValueActivated: (value) => {
                    if (!devicePanel.request("select", root.controlsToken, String(value)))
                        targetSelector.clearPreview();
                }
            }

            Ui.GlyphActionRow {
                objectName: "devicePanelHeaderActions"
                Layout.alignment: Qt.AlignVCenter
                model: headerActionsModel
                onTriggered: (id) => root.triggerHeader(id)
            }

            Ui.Separator {
                Layout.alignment: Qt.AlignVCenter
                Layout.preferredWidth: 1
                Layout.preferredHeight: 18
                visible: declaredActionsModel.count > 0
                orientation: Qt.Vertical
            }

            Ui.GlyphActionRow {
                objectName: "devicePanelDeclaredActionsRow"
                Layout.alignment: Qt.AlignVCenter
                visible: declaredActionsModel.count > 0
                model: declaredActionsModel
                onTriggered: (id) => root.triggerDeclaredAction(id)
            }
        }

        Ui.Label {
            objectName: "devicePanelConnectionRoot"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.connectionRootLabel !== ""
            text: root.connectionRootLabel
            inkRole: "secondaryText"
            sizeRole: "caption"
            elide: Text.ElideRight
            maximumLineCount: 1
        }

        Flow {
            objectName: "devicePanelObservations"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.observationEntries.length > 0
            spacing: Ui.Theme.metrics["SPACE_ROW"]

            Repeater {
                model: root.observationEntries.length

                Ui.StatusIndicator {
                    required property int index
                    role: root.observationRole(root.observationEntries[index])
                    label: String(root.observationEntries[index].compactLabel
                                   || root.observationEntries[index].label
                                   || root.observationEntries[index].id || "")
                        + ": " + root.observationValueText(root.observationEntries[index])
                }
            }
        }

        Ui.Card {
            objectName: "devicePanelScopesCard"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            insetRole: "none"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Ui.Theme.metrics["CONTROL_BORDER_WIDTH"]
                spacing: 0

                Ui.TabBar {
                    objectName: "devicePanelScopeTabs"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.scopeTabModel.length >= 2
                    model: root.scopeTabModel
                    currentValue: root.currentScope
                    onActivated: (value) => root.selectScope(String(value))
                }

                Ui.Separator {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.scopeTabModel.length >= 2
                }

                Ui.Label {
                    objectName: "devicePanelScopeNote"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.currentScopeNote !== ""
                    text: root.currentScopeNote
                    inkRole: "secondaryText"
                    sizeRole: "caption"
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    Layout.leftMargin: Ui.Theme.metrics["SPACE_ROW"]
                    Layout.rightMargin: Ui.Theme.metrics["SPACE_ROW"]
                }

                Ui.FeatureTree {
                    id: featureTree
                    objectName: "devicePanelFeatureTree"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    Layout.minimumHeight: 0
                    model: root.currentFilterModel
                    filterModel: root.currentFilterModel
                    searchQuery: root.searchQuery
                    favoritesOnly: root.favoritesOnly
                    searchPlaceholderText: qsTr("Search features")
                    onSearchQueryChanged: {
                        root.searchQuery = searchQuery;
                        if (root.currentScope !== "")
                            root.searchByScope[root.currentScope] = searchQuery;
                    }
                    onFavoritesOnlyChanged: {
                        root.favoritesOnly = favoritesOnly;
                        if (root.currentScope !== "")
                            root.favoritesOnlyByScope[root.currentScope] = favoritesOnly;
                    }
                    onEditRequested: (scope, name, token, value) => {
                        var entry = devicePanel.parameter(scope, name);
                        var kind = entry && entry.kind ? String(entry.kind) : "";
                        var accepted;
                        if (kind === "integer")
                            accepted = devicePanel.write(scope, name, token, value);
                        else if (kind === "float")
                            accepted = devicePanel.write(scope, name, token, Number(value));
                        else if (kind === "boolean")
                            accepted = devicePanel.write(scope, name, token, value === "true");
                        else
                            accepted = devicePanel.write(scope, name, token, value);
                        if (!accepted)
                            featureTree.discardPendingEdit();
                    }
                    onStepRequested: (scope, name, token, deltaText) => {
                        var entry = devicePanel.parameter(scope, name);
                        if (!entry || entry.exists !== true)
                            return;
                        var kind = entry.kind ? String(entry.kind) : "";
                        if (kind === "integer") {
                            if (!entry.valueText)
                                return;
                            devicePanel.write(scope, name, token,
                                              root.addIntegerText(String(entry.valueText),
                                                                  String(deltaText)));
                        } else if (kind === "float") {
                            devicePanel.write(scope, name, token,
                                              Number(entry.value) + Number(deltaText));
                        }
                    }
                    onExecuteRequested: (scope, name, token) => {
                        devicePanel.execute(scope, name, token);
                    }
                    onFavoriteToggleRequested: (scope, name, token) => {
                        var entry = devicePanel.parameter(scope, name);
                        var favorite = entry && entry.favorite === true;
                        devicePanel.setFavorite(scope, name, !favorite);
                    }
                }
            }
        }

        Ui.StatusBar {
            objectName: "devicePanelStatusBar"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            operationText: ""
            cancellable: false
            metrics: root.statusMetrics
            metricsDescription: root.statusDescription
        }
    }
}
