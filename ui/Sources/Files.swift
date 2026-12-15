import SwiftUI
import UniformTypeIdentifiers

// MARK: Files

/// Settings > the device's Files (the picked iOS) and Settings > Storage > an iOS version > Files: browse the guest's filesystem,
/// add files and folders from the host, move, rename, delete, and save copies out. The work goes through the guest
/// kernel's overlay rules (native/kern/guestfs.h), so iOS itself is never changed on disk: deleting part of it hides it.

/// State shared by every folder page of one browse: the filesystem, the item being moved, and a counter the pages
/// reload on after a change. Each pushed page gets it again with .environmentObject: a navigation destination takes
/// the stack's environment, not the link's, so it would not find it otherwise.
@MainActor final class FilesSession: ObservableObject {
    let fs: GuestFiles
    let name: String   // "iPhone 4 6.1.3", for messages
    @Published var moving: GuestFileEntry?
    @Published var revision = 0
    @Published var busy: String?   // what is being done, while a copy runs
    @Published var error: String?

    init(fs: GuestFiles, name: String) { self.fs = fs; self.name = name }

    nonisolated static func join(_ dir: String, _ name: String) -> String { (dir == "/" ? "" : dir) + "/" + name }
    nonisolated static func parent(_ path: String) -> String {
        guard let i = path.lastIndex(of: "/"), i != path.startIndex else { return "/" }
        return String(path[..<i])
    }

    /// Runs a file operation off the main thread (copies can be large), then reloads every page.
    func run(_ what: String, _ op: @escaping (GuestFiles) throws -> Void) {
        guard busy == nil else { return }
        busy = what
        let fs = fs
        Task {
            let failure: String? = await Task.detached(priority: .userInitiated) {
                do { try op(fs); return nil } catch { return FilesSession.message(error) }
            }.value
            busy = nil
            if let failure { error = failure }
            revision += 1
        }
    }

    nonisolated static func message(_ e: Error) -> String {
        guard let p = e as? POSIXError else { return e.localizedDescription }
        switch p.code {
        case .ENXIO: return "This iOS has not been started yet. Start it once, then its files can be changed."
        case .EEXIST: return "An item with that name is already there."
        case .ENOENT: return "That item is no longer there."
        case .ENOTDIR: return "That is not a folder."
        case .EINVAL: return "A folder cannot be moved into itself."
        case .EPERM: return "That cannot be changed."
        case .ENOSPC: return "There is not enough space."
        default: return p.localizedDescription
        }
    }
}

/// Entry point: the browse of one iOS (root folder "/").
struct FilesBrowser: View {
    @StateObject private var session: FilesSession

    init(fs: GuestFiles, name: String) { _session = StateObject(wrappedValue: FilesSession(fs: fs, name: name)) }

    var body: some View {
        FolderPage(path: "/").environmentObject(session)
    }
}

/// Mac: Files opens in a window of its own (apprt/mac/MacUI.swift FilesWindowController sets this), with the
/// profile and a name for its title. nil (iPhone): Files is a page in the settings stack.
@MainActor enum FilesWindow { static var open: ((_ profile: String, _ name: String) -> Void)? }

/// Files of one profile's iOS, or a note when this app has no guest filesystem to show.
struct FilesEntry: View {
    @EnvironmentObject var m: EmuModel
    let profile: String, name: String

    var body: some View {
        if let fs = m.backend.guestFiles(profile) { FilesBrowser(fs: fs, name: name) }
        else { Text("Files are not available here.").foregroundStyle(.secondary).navigationTitle("Files") }
    }
}

/// Places in "/" that people look for first.
private let filePlaces: [(title: String, path: String, icon: String)] = [
    ("Home", "/private/var/mobile", "house"),
    ("Media", "/private/var/mobile/Media", "photo.on.rectangle"),
    ("Documents", "/private/var/mobile/Documents", "doc"),
    ("Apps", "/private/var/mobile/Applications", "square.grid.2x2"),                      // iOS 2-7
    ("Apps", "/private/var/mobile/Containers/Bundle/Application", "square.grid.2x2"),     // iOS 8+
    ("App Data", "/private/var/mobile/Containers/Data/Application", "tray.full"),
]

/// Names for app container folders, which iOS names by UUID (as iFile shows them):
///  - iOS 2-7 /var/mobile/Applications/<UUID>/<Name>.app and iOS 8+ /var/mobile/Containers/Bundle/Application/<UUID>/
///    <Name>.app: the app's Info.plist (CFBundleDisplayName, else CFBundleName, else the .app's name);
///  - iOS 8+ /var/mobile/Containers/Data/Application/<UUID>: the bundle id in the container's metadata plist, named
///    from the bundle containers next to it.
enum AppNames {
    private static func bundleDir(_ dir: String) -> Bool {
        dir.hasSuffix("/mobile/Applications") || dir.hasSuffix("/Containers/Bundle/Application")
    }
    private static func dataDir(_ dir: String) -> Bool { dir.hasSuffix("/Containers/Data/Application") }
    private static func plist(_ fs: GuestFiles, _ path: String) -> [String: Any]? {
        guard let d = try? fs.read(path, max: 4 << 20) else { return nil }
        return (try? PropertyListSerialization.propertyList(from: d, format: nil)) as? [String: Any]
    }
    private static func looksLikeUUID(_ n: String) -> Bool { n.count == 36 && n.filter { $0 == "-" }.count == 4 }

    /// (bundle id, name) of the app in one bundle container folder.
    private static func app(_ fs: GuestFiles, _ folder: String) -> (id: String?, name: String)? {
        guard let a = (try? fs.list(folder))?.first(where: { $0.isFolder && $0.name.hasSuffix(".app") }) else { return nil }
        let info = plist(fs, a.path + "/Info.plist") ?? [:]
        let nonEmpty = { (k: String) in (info[k] as? String).flatMap { $0.isEmpty ? nil : $0 } }
        let name = nonEmpty("CFBundleDisplayName") ?? nonEmpty("CFBundleName") ?? String(a.name.dropLast(4))
        return (info["CFBundleIdentifier"] as? String, name)
    }

    /// The entries of `dir` with appName filled in where it is an app container folder, sorted by what shows.
    static func decode(_ fs: GuestFiles, dir: String, _ entries: [GuestFileEntry]) -> [GuestFileEntry] {
        let bundle = bundleDir(dir), data = dataDir(dir)
        guard bundle || data else { return entries }
        var byID: [String: String] = [:]
        if data {   // bundle id -> name, from ../../Bundle/Application
            let b = FilesSession.parent(FilesSession.parent(dir)) + "/Bundle/Application"
            for e in (try? fs.list(b)) ?? [] where e.isFolder {
                if let a = app(fs, e.path), let id = a.id { byID[id] = a.name }
            }
        }
        let out = entries.map { e -> GuestFileEntry in
            guard e.isFolder, looksLikeUUID(e.name) else { return e }
            var e = e
            if bundle { e.appName = app(fs, e.path)?.name }
            else if let id = plist(fs, e.path + "/.com.apple.mobile_container_manager.metadata.plist")?["MCMMetadataIdentifier"] as? String {
                e.appName = byID[id] ?? id
            }
            return e
        }
        return out.sorted { $0.title.localizedStandardCompare($1.title) == .orderedAscending }
    }
}

struct FolderPage: View {
    @EnvironmentObject var s: FilesSession
    let path: String

    @State private var entries: [GuestFileEntry] = []
    @State private var loadError: String?
    @State private var loaded = false
    @State private var importing = false
    @State private var naming: Naming?
    @State private var newName = ""
    @State private var deleting: GuestFileEntry?
    @State private var exported: URL?
    @State private var saving = false

    /// The name prompt: a new folder, or a new name for an item.
    enum Naming: Identifiable { case newFolder, rename(GuestFileEntry); var id: String { if case .rename(let e) = self { return e.path }; return "" } }

    private var title: String { path == "/" ? s.name : String(path[path.index(after: path.lastIndex(of: "/")!)...]) }
    @State private var placesFound: Set<String> = []   // "/" only: the places this iOS has
    private var places: [(title: String, path: String, icon: String)] { filePlaces.filter { placesFound.contains($0.path) } }

    var body: some View {
        List {
            if path == "/" && s.fs.erasePending {
                Section { Label("Reset is queued: all user data, and changes made here, go at the next start.",
                                systemImage: "exclamationmark.triangle").foregroundStyle(.orange) }
            }
            if !places.isEmpty {
                Section("Places") {
                    ForEach(places, id: \.path) { p in
                        NavigationLink { FolderPage(path: p.path).environmentObject(s) } label: { Label(p.title, systemImage: p.icon) }
                    }
                }
            }
            Section {
                if let loadError {
                    Text(loadError).foregroundStyle(.secondary)
                } else if loaded && entries.isEmpty {
                    Text("This folder is empty.").foregroundStyle(.secondary)
                }
                ForEach(entries) { e in row(e) }
            } footer: {
                if path == "/" && loadError == nil {
                    Text("Changes reach iOS at once. Apps that are open may only see them after they, or iOS, restart. "
                         + "Grey items are part of iOS itself.")
                }
            }
        }
        .navigationTitle(title)
        #if os(iOS)
        .navigationBarTitleDisplayMode(.inline)
        #endif
        .toolbar { toolbar }
        #if os(macOS)
        .safeAreaInset(edge: .bottom, spacing: 0) { macBar }
        #endif
        .task(id: s.revision) { await reload() }
        .refreshable { await reload() }
        .dropDestination(for: URL.self) { urls, _ in add(urls); return !urls.isEmpty }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.item, .folder], allowsMultipleSelection: true) { r in
            if case .success(let urls) = r { add(urls) }
        }
        .fileMover(isPresented: $saving, file: exported) { _ in
            if let exported { try? FileManager.default.removeItem(at: exported.deletingLastPathComponent()) }
            exported = nil
        }
        .alert(namingTitle, isPresented: Binding(get: { naming != nil }, set: { if !$0 { naming = nil } })) {
            TextField("Name", text: $newName)
            Button(namingAction) { commitName() }.disabled(!valid(newName))
            Button("Cancel", role: .cancel) { naming = nil }
        }
        .alert(deleteTitle, isPresented: Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } })) {
            Button("Delete", role: .destructive) {
                if let e = deleting { s.run("Deleting \(e.title)…") { try $0.remove(e.path) } }
                deleting = nil
            }
            Button("Cancel", role: .cancel) { deleting = nil }
        } message: {
            if let e = deleting {
                Text(e.system ? "\(e.title) is part of iOS itself. Deleting it can stop apps or iOS from working; Reset User Data brings it back."
                              : "\(e.title)\(e.appName != nil ? " (the app and its data in this folder)" : e.isFolder ? " and everything in it" : "") will be deleted. This cannot be undone.")
            }
        }
        .alert("Could Not Finish", isPresented: Binding(get: { s.error != nil }, set: { if !$0 { s.error = nil } })) {
            Button("OK", role: .cancel) { s.error = nil }
        } message: {
            Text(s.error ?? "")
        }
    }

    @ViewBuilder private func row(_ e: GuestFileEntry) -> some View {
        Group {
            if e.isFolder {
                NavigationLink { FolderPage(path: e.path).environmentObject(s) } label: { label(e) }
            } else {
                label(e)
            }
        }
        .contextMenu { actions(e) }
        #if os(iOS)
        .swipeActions {
            Button(role: .destructive) { deleting = e } label: { Label("Delete", systemImage: "trash") }
        }
        #endif
    }

    private func label(_ e: GuestFileEntry) -> some View {
        HStack {
            Image(systemName: icon(e)).foregroundStyle(e.isFolder ? Color.accentColor : .secondary).frame(width: 24)
            VStack(alignment: .leading, spacing: 2) {
                Text(e.title).lineLimit(1).truncationMode(.middle).foregroundStyle(e.system ? .secondary : .primary)
                Text(detail(e)).font(.caption).foregroundStyle(.secondary)
            }
            Spacer(minLength: 0)
            #if os(macOS)
            Menu { actions(e) } label: { Image(systemName: "ellipsis.circle") }
                .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
            #endif
        }
    }

    @ViewBuilder private func actions(_ e: GuestFileEntry) -> some View {
        Button { newName = e.name; naming = .rename(e) } label: { Label("Rename", systemImage: "pencil") }
        Button { s.moving = e } label: { Label("Move", systemImage: "folder") }
        Button { export(e) } label: { Label("Save a Copy…", systemImage: "square.and.arrow.down") }
        Divider()
        Button(role: .destructive) { deleting = e } label: { Label("Delete", systemImage: "trash") }
    }

    private var canAdd: Bool { s.busy == nil && loadError == nil }
    private func moveHereDisabled(_ mv: GuestFileEntry) -> Bool {
        FilesSession.parent(mv.path) == path || path == mv.path || path.hasPrefix(mv.path + "/") || loadError != nil || s.busy != nil
    }
    private func moveHere(_ mv: GuestFileEntry) {
        let to = FilesSession.join(path, mv.name)
        s.moving = nil
        s.run("Moving \(mv.name)…") { try $0.move(mv.path, to: to) }
    }

    /// iPhone: Add in the navigation bar, Move Here in the bottom bar.
    @ToolbarContentBuilder private var toolbar: some ToolbarContent {
        #if os(iOS)
        ToolbarItem(placement: .primaryAction) {
            if s.busy != nil {
                ProgressView().controlSize(.small)
            } else {
                Menu {
                    Button { importing = true } label: { Label("Add Files…", systemImage: "doc.badge.plus") }
                    Button { newName = ""; naming = .newFolder } label: { Label("New Folder", systemImage: "folder.badge.plus") }
                } label: { Label("Add", systemImage: "plus") }
                .disabled(loadError != nil)
            }
        }
        if let mv = s.moving {
            ToolbarItem(placement: .bottomBar) {
                HStack {
                    Button("Cancel") { s.moving = nil }
                    Spacer()
                    Button("Move “\(mv.name)” Here") { moveHere(mv) }.disabled(moveHereDisabled(mv))
                }
            }
        }
        #else
        ToolbarItem(placement: .primaryAction) { EmptyView() }
        #endif
    }

    #if os(macOS)
    /// Mac: the actions in a bar under the list, as Finder-style windows have them.
    private var macBar: some View {
        VStack(spacing: 0) {
            Divider()
            HStack(spacing: 8) {
                if let mv = s.moving {
                    Text("Moving “\(mv.name)”: open the folder to put it in.").foregroundStyle(.secondary).lineLimit(1)
                    Spacer()
                    Button("Cancel") { s.moving = nil }
                    Button("Move Here") { moveHere(mv) }.disabled(moveHereDisabled(mv)).keyboardShortcut(.defaultAction)
                } else {
                    Button { importing = true } label: { Label("Add Files…", systemImage: "doc.badge.plus") }.disabled(!canAdd)
                    Button { newName = ""; naming = .newFolder } label: { Label("New Folder", systemImage: "folder.badge.plus") }
                        .disabled(!canAdd)
                    Spacer()
                    if let busy = s.busy {
                        ProgressView().controlSize(.small)
                        Text(busy).foregroundStyle(.secondary).lineLimit(1)
                    } else {
                        Text("Drop files here to add them.").foregroundStyle(.tertiary)
                    }
                }
            }
            .padding(.horizontal, 12)
            .padding(.vertical, 8)
        }
        .background(.bar)
    }
    #endif

    private var namingTitle: String { if case .rename = naming { return "Rename" }; return "New Folder" }
    private var namingAction: String { if case .rename = naming { return "Rename" }; return "Create" }
    private var deleteTitle: String { "Delete \(deleting?.title ?? "")?" }
    private func valid(_ n: String) -> Bool {
        let t = n.trimmingCharacters(in: .whitespaces)
        return !t.isEmpty && !t.contains("/") && t != "." && t != ".."
    }
    private func commitName() {
        let n = newName.trimmingCharacters(in: .whitespaces)
        guard valid(n), let what = naming else { return }
        naming = nil
        switch what {
        case .newFolder:
            let p = FilesSession.join(path, n)
            s.run("Creating \(n)…") { try $0.makeFolder(p) }
        case .rename(let e):
            guard n != e.name else { return }
            let to = FilesSession.join(FilesSession.parent(e.path), n)
            s.run("Renaming \(e.name)…") { try $0.move(e.path, to: to) }
        }
    }

    /// Host files or folders (picked or dropped) into this folder.
    private func add(_ urls: [URL]) {
        guard !urls.isEmpty, loadError == nil else { return }
        let dir = path
        s.run(urls.count == 1 ? "Adding \(urls[0].lastPathComponent)…" : "Adding \(urls.count) items…") { fs in
            var firstError: Error?
            for u in urls {
                let scoped = u.startAccessingSecurityScopedResource()
                defer { if scoped { u.stopAccessingSecurityScopedResource() } }
                do { try fs.importItem(u, to: FilesSession.join(dir, u.lastPathComponent)) } catch { if firstError == nil { firstError = error } }
            }
            if let firstError { throw firstError }
        }
    }

    /// A copy out: made in a temporary folder, then the system's mover puts it where the user picks.
    private func export(_ e: GuestFileEntry) {
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("files-export-\(UUID().uuidString)", isDirectory: true)
        let out = dir.appendingPathComponent(e.name)
        s.run("Copying \(e.name)…") { fs in
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            do { try fs.exportItem(e.path, to: out) } catch { try? FileManager.default.removeItem(at: dir); throw error }
            Task { @MainActor in exported = out; saving = true }
        }
    }

    private func reload() async {
        let fs = s.fs, dir = path
        let r: Result<[GuestFileEntry], Error> = await Task.detached(priority: .userInitiated) {
            Result { AppNames.decode(fs, dir: dir, try fs.list(dir)) }
        }.value
        if dir == "/" {
            placesFound = await Task.detached(priority: .userInitiated) {
                Set(filePlaces.map(\.path).filter { (try? fs.list($0)) != nil })
            }.value
        }
        switch r {
        case .success(let list): entries = list; loadError = nil
        case .failure(let e): entries = []; loadError = FilesSession.message(e)
        }
        loaded = true
    }

    private func icon(_ e: GuestFileEntry) -> String {
        switch e.kind {
        case .folder: return e.name.hasSuffix(".app") || e.appName != nil ? "app" : "folder"
        case .folderLink: return "folder.badge.questionmark"
        case .link: return "arrow.turn.up.right"
        case .other: return "questionmark.square"
        case .file:
            let ext = (e.name as NSString).pathExtension.lowercased()
            if let t = UTType(filenameExtension: ext) {
                if t.conforms(to: .image) { return "photo" }
                if t.conforms(to: .audio) { return "music.note" }
                if t.conforms(to: .movie) { return "film" }
                if t.conforms(to: .propertyList) || t.conforms(to: .xml) { return "list.bullet.rectangle" }
                if t.conforms(to: .text) { return "doc.text" }
            }
            return ext == "ipa" ? "app.badge" : "doc"
        }
    }
    private func detail(_ e: GuestFileEntry) -> String {
        let date = e.modified.formatted(date: .abbreviated, time: .shortened)
        if e.appName != nil { return e.name }   // the container's UUID
        switch e.kind {
        case .file: return "\(ByteCountFormatter.string(fromByteCount: e.size, countStyle: .file)), \(date)"
        case .folderLink, .link: return "Shortcut"
        default: return date
        }
    }
}
