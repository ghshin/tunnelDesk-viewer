import AppKit

/// 접속 목록 창. 고른 주소를 여는 일과 지우는 일은 HostWindows가 맡는다.
final class HostListWindow: NSObject, NSTableViewDataSource, NSTableViewDelegate, NSTextFieldDelegate {
    let window: NSWindow
    private let store: HostStore
    private let onOpen: (HostAddress) -> Void
    private let onRename: () -> Void
    private let onRemove: (String) -> Void
    private let table = HostTable()
    private var hosts: [SavedHost] = []
    private var selectionButtons: [NSButton] = []
    private var isEndingEdit = false

    private static let size = NSSize(width: 520, height: 320)
    private static let margin: CGFloat = 16
    private static let nameColumn = NSUserInterfaceItemIdentifier("name")
    private static let addressColumn = NSUserInterfaceItemIdentifier("address")

    init(store: HostStore, onOpen: @escaping (HostAddress) -> Void, onRename: @escaping () -> Void, onRemove: @escaping (String) -> Void) {
        self.store = store
        self.onOpen = onOpen
        self.onRename = onRename
        self.onRemove = onRemove
        window = NSWindow(contentRect: NSRect(origin: .zero, size: Self.size), styleMask: [.titled, .closable, .miniaturizable, .resizable],
                          backing: .buffered, defer: true)
        super.init()
        window.title = Strings.hosts
        window.isReleasedWhenClosed = false
        window.contentMinSize = Self.size
        buildTable()
        buildContent()
        window.center()
    }

    func show() {
        refresh()
        if table.selectedRow < 0, !hosts.isEmpty { table.selectRowIndexes([0], byExtendingSelection: false) }
        if window.isMiniaturized { window.deminiaturize(nil) }
        window.makeKeyAndOrderFront(nil)
        window.makeFirstResponder(table)
    }

    func close() {
        endEditing()
        window.close()
    }

    /// 이름을 고치는 중에 목록을 다시 그리면 입력이 사라지므로 입력이 끝난 뒤에 그린다.
    private var isEditing: Bool { !isEndingEdit && (window.firstResponder as? NSTextView)?.isFieldEditor == true }

    /// 버튼을 눌러도 이름 입력칸은 포커스를 잃지 않는다. 목록이 바뀌기 전에 입력한 이름을 저장한다.
    private func endEditing() { if isEditing { window.makeFirstResponder(table) } }

    func refresh() {
        guard !isEditing else { return }
        let updated = store.hosts
        guard updated != hosts else { return updateButtons() }
        let selected = table.selectedRow
        let origin = hosts.indices.contains(selected) ? hosts[selected].origin : nil
        hosts = updated
        table.reloadData()
        let row = hosts.firstIndex { $0.origin == origin } ?? min(selected, hosts.count - 1) // 지운 줄의 다음 줄
        if row >= 0 { table.selectRowIndexes([row], byExtendingSelection: false) }
        updateButtons()
    }

    // MARK: - 화면

    private func buildTable() {
        for (identifier, title) in [(Self.nameColumn, Strings.hostName), (Self.addressColumn, Strings.hostAddress)] {
            let column = NSTableColumn(identifier: identifier)
            column.title = title
            column.width = (Self.size.width - 3 * Self.margin) / 2
            table.addTableColumn(column)
        }
        table.dataSource = self
        table.delegate = self
        table.target = self
        table.doubleAction = #selector(connectClickedRow)
        table.onDelete = { [weak self] in self?.remove() }
        table.allowsMultipleSelection = false
        table.usesAlternatingRowBackgroundColors = true
    }

    private func buildContent() {
        let scroll = NSScrollView()
        scroll.documentView = table
        scroll.hasVerticalScroller = true
        scroll.borderType = .bezelBorder

        let rename = button(Strings.rename, #selector(startRename))
        let delete = button(Strings.delete, #selector(remove))
        let connect = button(Strings.connect, #selector(connectSelected), key: "\r")
        selectionButtons = [rename, delete, connect]
        let buttons = NSStackView()
        buttons.setViews([button(Strings.add, #selector(add)), rename, delete], in: .leading)
        buttons.setViews([button(Strings.close, #selector(closeWindow), key: "\u{1b}"), connect], in: .trailing)

        let content = NSView()
        for view in [scroll, buttons] {
            view.translatesAutoresizingMaskIntoConstraints = false
            content.addSubview(view)
            view.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: Self.margin).isActive = true
            view.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -Self.margin).isActive = true
        }
        NSLayoutConstraint.activate([
            scroll.topAnchor.constraint(equalTo: content.topAnchor, constant: Self.margin),
            buttons.topAnchor.constraint(equalTo: scroll.bottomAnchor, constant: Self.margin),
            buttons.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -Self.margin),
        ])
        window.contentView = content
        window.setContentSize(Self.size)
        content.layoutSubtreeIfNeeded()
        table.sizeLastColumnToFit()
    }

    private func button(_ title: String, _ action: Selector, key: String = "") -> NSButton {
        let button = NSButton(title: title, target: self, action: action)
        button.keyEquivalent = key
        return button
    }

    private func updateButtons() { selectionButtons.forEach { $0.isEnabled = table.selectedRow >= 0 } }

    func numberOfRows(in tableView: NSTableView) -> Int { hosts.count }
    func tableViewSelectionDidChange(_ notification: Notification) { updateButtons() }

    func tableView(_ tableView: NSTableView, viewFor column: NSTableColumn?, row: Int) -> NSView? {
        let isName = column?.identifier == Self.nameColumn
        let field = NSTextField(labelWithString: isName ? hosts[row].label : hosts[row].origin)
        field.lineBreakMode = .byTruncatingTail
        field.isEditable = isName
        field.delegate = isName ? self : nil
        field.identifier = NSUserInterfaceItemIdentifier(hosts[row].origin) // 고치는 사이 순서가 바뀌어도 같은 호스트에 저장한다
        let cell = NSTableCellView()
        cell.addSubview(field)
        cell.textField = field
        field.translatesAutoresizingMaskIntoConstraints = false
        NSLayoutConstraint.activate([
            field.leadingAnchor.constraint(equalTo: cell.leadingAnchor, constant: 2),
            field.trailingAnchor.constraint(equalTo: cell.trailingAnchor, constant: -2),
            field.centerYAnchor.constraint(equalTo: cell.centerYAnchor),
        ])
        return cell
    }

    // MARK: - 연결과 추가

    @objc private func connectClickedRow() { if table.clickedRow >= 0 { connectSelected() } }

    @objc private func connectSelected() {
        endEditing()
        guard hosts.indices.contains(table.selectedRow), let address = HostAddress(hosts[table.selectedRow].origin) else { return }
        onOpen(address)
    }

    @objc func add() {
        endEditing()
        ask(text: "", hint: Strings.addressHint)
    }

    private func ask(text: String, hint: String) {
        let alert = NSAlert()
        alert.messageText = Strings.addressTitle
        alert.informativeText = hint
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 320, height: 24))
        field.stringValue = text
        alert.accessoryView = field
        alert.addButton(withTitle: Strings.connect)
        alert.addButton(withTitle: Strings.cancel)
        alert.window.initialFirstResponder = field
        alert.beginSheetModal(for: window) { [weak self] response in
            guard response == .alertFirstButtonReturn else { return }
            DispatchQueue.main.async { // 시트가 닫힌 뒤에 창을 바꾼다
                if let address = HostAddress(field.stringValue) { self?.onOpen(address) }
                else { self?.ask(text: field.stringValue, hint: Strings.addressInvalid + "\n" + Strings.addressHint) }
            }
        }
    }

    // MARK: - 이름 바꾸기와 삭제

    @objc private func startRename() {
        guard table.selectedRow >= 0 else { return }
        table.editColumn(0, row: table.selectedRow, with: nil, select: true)
    }

    func controlTextDidEndEditing(_ notification: Notification) {
        guard let field = notification.object as? NSTextField, let origin = field.identifier?.rawValue else { return }
        isEndingEdit = true
        defer { isEndingEdit = false }
        // 고치지 않은 주소가 이름으로 굳지 않게 한다. 고치는 사이 호스트가 알려 온 이름도 덮어쓰지 않는다.
        let shown = hosts.first { $0.origin == origin }?.label
        if field.stringValue != shown { store.rename(origin, to: field.stringValue) }
        onRename()
        // 앞뒤 공백을 지우거나 이름을 비우면 입력한 것과 다르게 보이므로 저장한 것으로 다시 적는다.
        field.stringValue = store.label(of: origin)
    }

    /// 이름을 고치는 중의 Enter와 Esc는 연결이나 닫기가 아니라 이름 입력을 끝낸다.
    func control(_ control: NSControl, textView: NSTextView, doCommandBy command: Selector) -> Bool {
        guard command == #selector(NSResponder.insertNewline(_:)) || command == #selector(NSResponder.cancelOperation(_:)) else { return false }
        if command == #selector(NSResponder.cancelOperation(_:)) { control.abortEditing() }
        window.makeFirstResponder(table)
        refresh()
        return true
    }

    @objc private func remove() {
        endEditing()
        guard hosts.indices.contains(table.selectedRow) else { return }
        let host = hosts[table.selectedRow]
        let alert = NSAlert()
        alert.messageText = Strings.removeConfirm(host.label)
        alert.informativeText = host.origin + "\n\n" + Strings.removeHint // 이름은 호스트가 정한 것일 수 있다
        alert.addButton(withTitle: Strings.delete).hasDestructiveAction = true
        alert.addButton(withTitle: Strings.cancel)
        alert.beginSheetModal(for: window) { [weak self] response in
            if response == .alertFirstButtonReturn { self?.onRemove(host.origin) }
        }
    }

    @objc private func closeWindow() { close() }
}

/// 삭제 키를 알려 주는 표.
private final class HostTable: NSTableView {
    var onDelete: (() -> Void)?

    override func keyDown(with event: NSEvent) {
        let deleteKeys: [NSEvent.SpecialKey] = [.delete, .deleteForward, .backspace]
        if let key = event.specialKey, deleteKeys.contains(key) { onDelete?() } else { super.keyDown(with: event) }
    }
}
