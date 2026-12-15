import Foundation

/// GuestFiles (ui/Sources/Model.swift) for the iPhone and Mac apps: native/kern/guestfs.h on the dirs
/// purplish_fs_paths gives for a profile. Both apps' bridging headers declare the C calls.
final class NativeGuestFiles: GuestFiles {
    let root: String, overlay: String
    let erasePending: Bool

    init?(profile: String) {
        var r = [CChar](repeating: 0, count: 1024), o = [CChar](repeating: 0, count: 1024)
        var erase = false
        guard purplish_fs_paths(profile, &r, &o, Int32(r.count), &erase) else { return nil }
        root = String(cString: r)
        overlay = String(cString: o)
        erasePending = erase
    }

    private func check(_ e: Int32) throws {
        if e != 0 { throw POSIXError(POSIXErrorCode(rawValue: e) ?? .EIO) }
    }

    func list(_ dir: String) throws -> [GuestFileEntry] {
        var out: UnsafeMutablePointer<CChar>?
        var len = 0
        try check(purplish_fs_list(root, overlay, dir, &out, &len))
        defer { purplish_fs_free(out) }
        guard let out, len > 0 else { return [] }
        let data = Data(bytes: out, count: len)
        // Records "<kind>\t<size>\t<mtime>\t<flags>\t<name>\0"; the name may hold tabs, so it is everything after the 4th.
        return data.split(separator: 0).compactMap { rec in
            let f = rec.split(separator: UInt8(ascii: "\t"), maxSplits: 4, omittingEmptySubsequences: false)
            guard f.count == 5, let name = String(data: Data(f[4]), encoding: .utf8) else { return nil }
            let kind: GuestFileEntry.Kind
            switch f[0].first {
            case UInt8(ascii: "d"): kind = .folder
            case UInt8(ascii: "f"): kind = .file
            case UInt8(ascii: "L"): kind = .folderLink
            case UInt8(ascii: "l"): kind = .link
            default: kind = .other
            }
            let num = { (s: Data.SubSequence) in Int64(String(decoding: s, as: UTF8.self)) ?? 0 }
            return GuestFileEntry(name: name, path: (dir == "/" ? "" : dir) + "/" + name, kind: kind, size: num(f[1]),
                                  modified: Date(timeIntervalSince1970: TimeInterval(num(f[2]))),
                                  system: f[3].first == UInt8(ascii: "s"))
        }
    }
    func makeFolder(_ path: String) throws { try check(purplish_fs_mkdir(root, overlay, path)) }
    func remove(_ path: String) throws { try check(purplish_fs_remove(root, overlay, path)) }
    func move(_ from: String, to: String) throws { try check(purplish_fs_move(root, overlay, from, to)) }
    func importItem(_ url: URL, to path: String) throws { try check(purplish_fs_import(root, overlay, url.path, path)) }
    func exportItem(_ path: String, to url: URL) throws { try check(purplish_fs_export(root, overlay, path, url.path)) }
    func read(_ path: String, max: Int) throws -> Data {
        var out: UnsafeMutablePointer<CChar>?
        var len = 0
        try check(purplish_fs_read(root, overlay, path, max, &out, &len))
        defer { purplish_fs_free(out) }
        guard let out, len > 0 else { return Data() }
        return Data(bytes: out, count: len)
    }
}
