// nn::fs on top of Android folders.
//
// The RomFS is a read-only folder. A save or a cache is a folder with:
//   committed/  what was confirmed
//   work/       the copy the game sees while it is mounted
//   next.tmp/   a commit copied half way: it is discarded
//   next/       a complete commit that has not replaced committed/ yet
// Commit copies work/ to next.tmp/ and renames it to next/: that is the moment it counts.
// If it is cut before, the previous one stays; if after, it is completed on mounting.
#include "fs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <vector>

#include "os_sync.h"
#include "runtime.h"

namespace {

namespace files = std::filesystem;

// Module 2. main only tells these descriptions apart, and those from 30 to 45, which all
// mean out of space. kOther is our own: main treats it like any other error.
constexpr uint32_t failure(uint32_t description) { return 2 | description << 9; }
constexpr uint32_t kOk = 0, kNotFound = failure(1), kExists = failure(2), kLocked = failure(7),
                   kNoSpace = failure(30), kOther = failure(8000);

constexpr int kRead = 1, kWrite = 2, kAppend = 4;           // OpenFile modes
constexpr int kListFolders = 1, kListFiles = 2;             // OpenDirectory modes
constexpr int kEntryFolder = 0, kEntryFile = 1;             // DirectoryEntryType
constexpr uint32_t kFlushOption = 1;                        // WriteOption

struct DirectoryEntry {
    char name[0x301];
    // main does not read what follows: assumed positions.
    char reserved[3];
    int8_t type;
    int64_t size;
};
static_assert(sizeof(DirectoryEntry) == 0x310);

struct CacheStorageInfo {
    int32_t index;
    int32_t reserved[7];
};
static_assert(sizeof(CacheStorageInfo) == 32);

struct Mount {
    std::string root;     // folder the game sees
    std::string storage;  // folder that holds committed/; empty for the RomFS
    // Changing a file takes it shared, and committing, exclusive: that way the copy does not
    // catch a write half way.
    std::shared_mutex changes;
    std::atomic<bool> dirty = false;

    bool writable() const { return !storage.empty(); }
};

struct File {
    int descriptor, mode;
    std::string path;
    std::shared_ptr<Mount> mount;
    ~File() { close(descriptor); }
};

struct Listing {
    std::vector<DirectoryEntry> entries;
    size_t next = 0;
};

struct CacheListing {
    std::vector<int> indices;
    size_t next = 0;
};

// Protects everything below. It is not held while reading, writing or committing.
std::mutex state;
std::string rom_folder, data_folder;
std::map<std::string, std::shared_ptr<Mount>, std::less<>> mounts;
std::map<void *, std::shared_ptr<File>> open_files;
std::map<void *, std::unique_ptr<Listing>> open_folders;
std::map<void *, std::unique_ptr<CacheListing>> open_cache_lists;

uint32_t from_errno(int error, const char *action, const char *path) {
    switch (error) {
        case ENOENT: case ENOTDIR: return kNotFound;
        case EEXIST: return kExists;
        case ENOSPC: case EDQUOT:
            recomp_log("fs: %s(%s): out of space", action, path);
            return kNoSpace;
    }
    recomp_log("fs: %s(%s): %s", action, path, strerror(error));
    return kOther;
}

uint32_t invalid(const char *action, const char *path, const char *reason) {
    recomp_log("fs: %s(%s): %s", action, path, reason);
    return kOther;
}

// Resolves "." and ".." inside the mount. Returns false if it goes out of it.
bool normalize(std::string_view path, std::string *out) {
    std::vector<std::string_view> parts;
    while (!path.empty()) {
        size_t end = std::min(path.find('/'), path.size());
        std::string_view part = path.substr(0, end);
        path.remove_prefix(std::min(end + 1, path.size()));
        if (part.empty() || part == ".") continue;
        if (part != "..") {
            parts.push_back(part);
        } else if (parts.empty()) {
            return false;
        } else {
            parts.pop_back();
        }
    }
    for (auto part : parts) out->append("/").append(part);
    return true;
}

struct Resolved {
    std::shared_ptr<Mount> mount;
    std::string path;
};

uint32_t resolve(const char *action, const char *path, bool write, Resolved *out) {
    const char *colon = strchr(path, ':');
    if (!colon) return invalid(action, path, "path without a mount");
    {
        std::lock_guard lock(state);
        auto found = mounts.find(std::string_view(path, colon - path));
        if (found != mounts.end()) out->mount = found->second;
    }
    if (!out->mount) return invalid(action, path, "unknown mount");
    if (write && !out->mount->writable()) return invalid(action, path, "read-only mount");
    std::string inside;
    if (!normalize(colon + 1, &inside)) return invalid(action, path, "goes out of the mount");
    out->path = out->mount->root + inside;
    // For a wide screen, the files of the interface that tools/assets/wide.py changed.
    if (recomp_screen_width() != 1280 && out->mount->root == rom_folder) {
        std::string changed = rom_folder + "/wide" + std::to_string(recomp_screen_width() * 3 / 2) + inside;
        struct stat info;
        if (!stat(changed.c_str(), &info) && S_ISREG(info.st_mode)) out->path = changed;
    }
    return kOk;
}

// Makes a change in a mount without crossing with Commit.
template <class F>
auto modify(Mount &mount, F change) {
    std::shared_lock lock(mount.changes);
    mount.dirty = true;
    return change();
}

bool sync_path(const std::string &path) {
    int descriptor = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (descriptor < 0) return false;
    bool ok = fsync(descriptor) == 0;
    int error = errno;
    close(descriptor);
    errno = error;
    return ok;
}

// Copies a whole folder. With `durable`, it is on the disk when this returns.
std::error_code copy_tree(const std::string &from, const std::string &to, bool durable) {
    std::error_code error;
    files::create_directory(to, error);
    if (error) return error;
    std::vector<std::string> copied = {to};
    files::recursive_directory_iterator it(from, error), end;
    while (!error && it != end) {
        std::string target = to + it->path().string().substr(from.size());
        bool folder = it->is_directory(error);
        if (error) break;
        if (folder) files::create_directory(target, error);
        else files::copy_file(it->path(), target, error);
        if (error) break;
        copied.push_back(target);
        it.increment(error);
    }
    if (error || !durable) return error;
    for (auto &path : copied)
        if (!sync_path(path)) return {errno, std::generic_category()};
    return {};
}

bool exists(const std::string &path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

bool storage_exists(const std::string &storage) {
    return exists(storage + "/committed") || exists(storage + "/next");
}

// If there is a complete commit pending, puts it in its place.
std::error_code settle(const std::string &storage) {
    std::error_code error;
    std::string next = storage + "/next", committed = storage + "/committed";
    if (!exists(next)) return error;
    files::remove_all(committed, error);
    if (!error) files::rename(next, committed, error);
    if (!error && !sync_path(storage)) error = {errno, std::generic_category()};
    return error;
}

uint32_t create_storage(const char *action, const std::string &storage) {
    std::error_code error;
    files::create_directories(storage + "/committed", error);
    if (!error && !sync_path(storage)) error = {errno, std::generic_category()};
    return error ? from_errno(error.value(), action, storage.c_str()) : kOk;
}

// Call it with `state` taken.
bool storage_mounted(const std::string &storage) {
    return std::any_of(mounts.begin(), mounts.end(),
                       [&](auto &item) { return item.second->storage == storage; });
}

uint32_t mount_storage(const char *action, const char *name, const std::string &storage) {
    std::lock_guard lock(state);
    if (mounts.count(name)) return invalid(action, name, "the name is already mounted");
    if (storage_mounted(storage)) return kLocked;
    if (!storage_exists(storage)) return kNotFound;
    auto mount = std::make_shared<Mount>();
    mount->storage = storage;
    mount->root = storage + "/work";
    std::error_code error = settle(storage);
    if (!error) files::remove_all(storage + "/next.tmp", error);
    if (!error) files::remove_all(mount->root, error);
    if (!error) error = copy_tree(storage + "/committed", mount->root, false);
    if (error) return from_errno(error.value(), action, storage.c_str());
    mounts.emplace(name, std::move(mount));
    return kOk;
}

// Adds to the definition of the pause menu the button to save the log, which game_menu.cpp makes, and
// puts the others closer. Here, and not in the conversion, because that would have to be done again.
// Returns another file with the changes, or the same one.
int with_log_button(const std::string &path, int descriptor) {
    constexpr std::string_view name = "/Game/GUI/Platform/NX/PauseScreen.sjson", below = "AttachTo = \"DisplaySettingsButton\"";
    if (!std::string_view(path).ends_with(name) || data_folder.empty()) return descriptor;
    struct stat info;
    if (fstat(descriptor, &info)) return descriptor;
    std::string text(info.st_size, 0);
    if (pread(descriptor, text.data(), text.size(), 0) != info.st_size) return descriptor;
    size_t give_up = text.find("\n    GiveUpButton ="), attach = text.find(below);
    if (give_up == text.npos || attach == text.npos || attach < give_up) return descriptor;  // not the one of tools/assets/wide.py
    text.replace(attach, below.size(), "AttachTo = \"SaveLogButton\"");
    for (auto [old, now] : {std::pair("OffsetY = 62", "OffsetY = 54"), std::pair("OffsetY = 78", "OffsetY = 64")})
        for (size_t at = 0; (at = text.find(old, at)) != text.npos;) text.replace(at, strlen(old), now);
    text.insert(give_up, "\n    DisplaySettingsButton =\n    {\n      InheritFrom = \"DisplaySettingsButton\"\n      OffsetY = 54\n    }"
                         "\n    SaveLogButton =\n    {\n      InheritFrom = \"SettingsButton\"\n"
                         "      AttachTo = \"DisplaySettingsButton\"\n      OffsetY = 54\n    }");
    std::string changed = data_folder + "/menu.tmp";
    int out = open(changed.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) return descriptor;
    unlink(changed.c_str());  // it goes away when it is closed
    if (pwrite(out, text.data(), text.size(), 0) != static_cast<ssize_t>(text.size())) {
        close(out);
        return descriptor;
    }
    close(descriptor);
    return out;
}

// Empty if the data folder has not been set yet.
std::string storage_path(const char *action, const char *name) {
    std::lock_guard lock(state);
    if (data_folder.empty()) {
        invalid(action, name, "the data folder is missing");
        return {};
    }
    return data_folder + "/" + name;
}

// A single local user: the save does not depend on the Uid.
std::string save_path(const char *action) { return storage_path(action, "save"); }

std::string cache_path(const char *action, int index) {
    return storage_path(action, ("cache/" + std::to_string(index)).c_str());
}

std::shared_ptr<File> find_file(const char *action, void *handle) {
    std::lock_guard lock(state);
    auto found = open_files.find(handle);
    if (found == open_files.end()) os_fatal("fs: %s on a file that is not open: %p", action, handle);
    return found->second;
}

// Call it with `state` taken.
bool is_open(const std::string &path, int mode) {
    return std::any_of(open_files.begin(), open_files.end(), [&](auto &item) {
        return item.second->path == path && item.second->mode & mode;
    });
}

uint32_t read_file(void *handle, int64_t offset, char *buffer, size_t size, size_t *done) {
    auto file = find_file("ReadFile", handle);
    const char *path = file->path.c_str();
    *done = 0;
    if (!(file->mode & kRead)) return invalid("ReadFile", path, "not opened for reading");
    struct stat info;
    if (fstat(file->descriptor, &info)) return from_errno(errno, "ReadFile", path);
    if (offset < 0 || offset > info.st_size) return invalid("ReadFile", path, "position outside of the file");
    while (*done < size) {
        ssize_t n = pread64(file->descriptor, buffer + *done, size - *done, offset + *done);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return from_errno(errno, "ReadFile", path);
        if (!n) break;
        *done += n;
    }
    return kOk;
}

}  // namespace

bool recomp_set_folders(const char *rom, const char *data) {
    for (const char *path : {rom, data}) {
        struct stat info;
        if (path && (stat(path, &info) || !S_ISDIR(info.st_mode))) {
            recomp_log("fs: not a folder: %s", path);
            return false;
        }
    }
    std::lock_guard lock(state);
    if (rom) rom_folder = rom;
    std::string wide = rom_folder + "/wide" + std::to_string(recomp_screen_width() * 3 / 2);
    if (rom && recomp_screen_width() != 1280 && access(wide.c_str(), R_OK))
        recomp_log("fs: %s is missing: the menus will be off center (tools/assets/wide.py)", wide.c_str());
    if (data) data_folder = data;
    return true;
}

const std::string &fs_data_folder() { return data_folder; }
const std::string &fs_rom_folder() { return rom_folder; }

bool fs_translate(const char *path, bool write, std::string *out) {
    if (!strchr(path, ':')) {
        *out = path;
        return true;
    }
    Resolved target;
    if (resolve("fopen", path, write, &target)) {
        errno = target.mount && write && !target.mount->writable() ? EROFS : ENOENT;
        return false;
    }
    if (write) target.mount->dirty = true;
    *out = target.path;
    return true;
}

extern "C" {

// Mounts

// main only mounts the RomFS if the size is not 0. The buffer it reserves is not used.
uint32_t hle__ZN2nn2fs22QueryMountRomCacheSizeEPm(size_t *size) {
    *size = 4096;
    return kOk;
}

uint32_t hle__ZN2nn2fs8MountRomEPKcPvm(const char *name, void *, size_t) {
    std::lock_guard lock(state);
    if (rom_folder.empty()) return invalid("MountRom", name, "the RomFS folder is missing");
    if (mounts.count(name)) return invalid("MountRom", name, "the name is already mounted");
    auto mount = std::make_shared<Mount>();
    mount->root = rom_folder;
    mounts.emplace(name, std::move(mount));
    return kOk;
}

uint32_t hle__ZN2nn2fs14EnsureSaveDataERKNS_7account3UidE(const void *) {
    std::string storage = save_path("EnsureSaveData");
    if (storage.empty()) return kOther;
    return storage_exists(storage) ? kOk : create_storage("EnsureSaveData", storage);
}

uint32_t hle__ZN2nn2fs13MountSaveDataEPKcRKNS_7account3UidE(const char *name, const void *) {
    std::string storage = save_path("MountSaveData");
    return storage.empty() ? kOther : mount_storage("MountSaveData", name, storage);
}

uint32_t hle__ZN2nn2fs17MountCacheStorageEPKci(const char *name, int index) {
    std::string storage = cache_path("MountCacheStorage", index);
    return storage.empty() ? kOther : mount_storage("MountCacheStorage", name, storage);
}

// As on the console, unmounting discards what was not committed.
void hle__ZN2nn2fs7UnmountEPKc(const char *name) {
    std::lock_guard lock(state);
    auto found = mounts.find(std::string_view(name));
    if (found == mounts.end()) {
        recomp_log("fs: Unmount(%s): it was not mounted", name);
        return;
    }
    auto &mount = found->second;
    for (auto &item : open_files)
        if (item.second->mount == mount)
            recomp_log("fs: Unmount(%s): %s is still open", name, item.second->path.c_str());
    if (mount->dirty) recomp_log("fs: Unmount(%s): uncommitted changes are discarded", name);
    // If another thread is committing, mounting again has to wait until it ends.
    { std::unique_lock wait(mount->changes); }
    mounts.erase(found);
}

uint32_t hle__ZN2nn2fs6CommitEPKc(const char *name) {
    std::shared_ptr<Mount> mount;
    {
        std::lock_guard lock(state);
        auto found = mounts.find(std::string_view(name));
        if (found == mounts.end()) return invalid("Commit", name, "unknown mount");
        mount = found->second;
        if (!mount->writable()) return invalid("Commit", name, "read-only mount");
        for (auto &item : open_files)
            if (item.second->mount == mount && item.second->mode & kWrite)
                recomp_log("fs: Commit(%s): %s is still open", name, item.second->path.c_str());
    }
    std::unique_lock lock(mount->changes);
    if (!mount->dirty) return kOk;
    const std::string &storage = mount->storage;
    std::string temporary = storage + "/next.tmp";
    // An earlier commit may have been left complete but not in its place.
    std::error_code error = settle(storage);
    if (!error) files::remove_all(temporary, error);
    if (!error) error = copy_tree(mount->root, temporary, true);
    if (!error) files::rename(temporary, storage + "/next", error);
    if (!error && !sync_path(storage)) error = {errno, std::generic_category()};
    if (!error) error = settle(storage);
    if (error) return from_errno(error.value(), "Commit", storage.c_str());
    mount->dirty = false;
    return kOk;
}

// Android already keeps in memory what is read.
void hle__ZN2nn2fs25EnableGlobalFileDataCacheEPvm(void *, size_t) {}
void hle__ZN2nn2fs26DisableGlobalFileDataCacheEv() {}

// Files

uint32_t hle__ZN2nn2fs10CreateFileEPKcl(const char *path, int64_t size) {
    Resolved target;
    if (uint32_t error = resolve("CreateFile", path, true, &target)) return error;
    if (size < 0) return invalid("CreateFile", path, "negative length");
    return modify(*target.mount, [&]() -> uint32_t {
        int descriptor = open(target.path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (descriptor < 0) return from_errno(errno, "CreateFile", path);
        int error = ftruncate64(descriptor, size) ? errno : 0;
        close(descriptor);
        if (!error) return kOk;
        unlink(target.path.c_str());
        return from_errno(error, "CreateFile", path);
    });
}

uint32_t hle__ZN2nn2fs10DeleteFileEPKc(const char *path) {
    Resolved target;
    if (uint32_t error = resolve("DeleteFile", path, true, &target)) return error;
    {
        std::lock_guard lock(state);
        if (is_open(target.path, kRead | kWrite)) return kLocked;
    }
    return modify(*target.mount, [&] {
        // unlink answers EISDIR or EPERM for a folder: DeleteFile does not find it.
        struct stat info;
        if (!stat(target.path.c_str(), &info) && S_ISDIR(info.st_mode)) return kNotFound;
        return unlink(target.path.c_str()) ? from_errno(errno, "DeleteFile", path) : kOk;
    });
}

uint32_t hle__ZN2nn2fs12GetEntryTypeEPNS0_18DirectoryEntryTypeEPKc(int32_t *type, const char *path) {
    Resolved target;
    if (uint32_t error = resolve("GetEntryType", path, false, &target)) return error;
    struct stat info;
    if (stat(target.path.c_str(), &info)) return from_errno(errno, "GetEntryType", path);
    *type = S_ISDIR(info.st_mode) ? kEntryFolder : kEntryFile;
    return kOk;
}

// On failure it leaves the handle at 0: main closes some without looking at the result first.
uint32_t hle__ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci(void **handle, const char *path, int mode) {
    *handle = nullptr;
    if (!(mode & (kRead | kWrite)) || mode & ~(kRead | kWrite | kAppend))
        return invalid("OpenFile", path, "invalid mode");
    Resolved target;
    if (uint32_t error = resolve("OpenFile", path, mode & kWrite, &target)) return error;
    std::lock_guard lock(state);
    // Whoever writes a file has it exclusively.
    if (is_open(target.path, mode & kWrite ? kRead | kWrite : kWrite)) {
        recomp_log("fs: OpenFile(%s): already open", path);
        return kLocked;
    }
    int flags = !(mode & kWrite) ? O_RDONLY : mode & kRead ? O_RDWR : O_WRONLY;
    int descriptor = open(target.path.c_str(), flags | O_CLOEXEC);
    struct stat info;
    int error = descriptor < 0 || fstat(descriptor, &info) ? errno : 0;
    if (error == EISDIR || (!error && S_ISDIR(info.st_mode))) error = ENOENT;
    if (error) {
        if (descriptor >= 0) close(descriptor);
        if (error == ENOENT) recomp_log("fs: OpenFile(%s): does not exist", path);
        return from_errno(error, "OpenFile", path);
    }
    if (mode == kRead) descriptor = with_log_button(target.path, descriptor);
    auto file = std::make_shared<File>(descriptor, mode, std::move(target.path), std::move(target.mount));
    *handle = file.get();
    open_files.emplace(*handle, std::move(file));
    return kOk;
}

void hle__ZN2nn2fs9CloseFileENS0_10FileHandleE(void *handle) {
    if (!handle) {
        recomp_log("fs: CloseFile on a file that could not be opened");
        return;
    }
    find_file("CloseFile", handle);
    std::lock_guard lock(state);
    open_files.erase(handle);
}

uint32_t hle__ZN2nn2fs11GetFileSizeEPlNS0_10FileHandleE(int64_t *size, void *handle) {
    auto file = find_file("GetFileSize", handle);
    struct stat info;
    if (fstat(file->descriptor, &info)) return from_errno(errno, "GetFileSize", file->path.c_str());
    *size = info.st_size;
    return kOk;
}

uint32_t hle__ZN2nn2fs8ReadFileEPmNS0_10FileHandleElPvm(size_t *done, void *handle, int64_t offset,
                                                      void *buffer, size_t size) {
    return read_file(handle, offset, static_cast<char *>(buffer), size, done);
}

// With nowhere to report how much it read, reading less is an error.
uint32_t hle__ZN2nn2fs8ReadFileENS0_10FileHandleElPvm(void *handle, int64_t offset, void *buffer,
                                                    size_t size) {
    size_t done;
    if (uint32_t error = read_file(handle, offset, static_cast<char *>(buffer), size, &done)) return error;
    if (done == size) return kOk;
    recomp_log("fs: ReadFile: it asks for %zu bytes and there are %zu", size, done);
    return kOther;
}

uint32_t hle__ZN2nn2fs9WriteFileENS0_10FileHandleElPKvmRKNS0_11WriteOptionE(
    void *handle, int64_t offset, const void *buffer, size_t size, const uint32_t *option) {
    auto file = find_file("WriteFile", handle);
    const char *path = file->path.c_str();
    if (!(file->mode & kWrite)) return invalid("WriteFile", path, "not opened for writing");
    if (*option & ~kFlushOption) return invalid("WriteFile", path, "unknown option");
    return modify(*file->mount, [&]() -> uint32_t {
        struct stat info;
        if (fstat(file->descriptor, &info)) return from_errno(errno, "WriteFile", path);
        int64_t end;
        if (offset < 0 || __builtin_add_overflow(offset, size, &end))
            return invalid("WriteFile", path, "invalid position");
        if (end > info.st_size && !(file->mode & kAppend))
            return invalid("WriteFile", path, "goes past the end without permission to grow");
        for (size_t done = 0; done < size;) {
            ssize_t n = pwrite64(file->descriptor, static_cast<const char *>(buffer) + done, size - done,
                                 offset + done);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) return from_errno(errno, "WriteFile", path);
            done += n;
        }
        return kOk;
    });
}

// There is nothing of ours to flush: what was written is already visible, and Commit makes it last.
uint32_t hle__ZN2nn2fs9FlushFileENS0_10FileHandleE(void *handle) {
    find_file("FlushFile", handle);
    return kOk;
}

// Folders

uint32_t hle__ZN2nn2fs15CreateDirectoryEPKc(const char *path) {
    Resolved target;
    if (uint32_t error = resolve("CreateDirectory", path, true, &target)) return error;
    return modify(*target.mount, [&] {
        return mkdir(target.path.c_str(), 0700) ? from_errno(errno, "CreateDirectory", path) : kOk;
    });
}

// Like OpenFile, it leaves 0 on failure: main goes on to read the folder without looking at the result.
uint32_t hle__ZN2nn2fs13OpenDirectoryEPNS0_15DirectoryHandleEPKci(void **handle, const char *path, int mode) {
    *handle = nullptr;
    if (!(mode & (kListFolders | kListFiles)) || mode & ~(kListFolders | kListFiles))
        return invalid("OpenDirectory", path, "invalid mode");
    Resolved target;
    if (uint32_t error = resolve("OpenDirectory", path, false, &target)) return error;
    std::unique_ptr<DIR, int (*)(DIR *)> folder(opendir(target.path.c_str()), closedir);
    if (!folder) return from_errno(errno, "OpenDirectory", path);
    auto listing = std::make_unique<Listing>();
    errno = 0;
    while (dirent *item = readdir(folder.get())) {
        struct stat info;
        if (!strcmp(item->d_name, ".") || !strcmp(item->d_name, "..")) continue;
        if (fstatat(dirfd(folder.get()), item->d_name, &info, 0)) break;
        bool is_folder = S_ISDIR(info.st_mode);
        if (mode & (is_folder ? kListFolders : kListFiles)) {
            DirectoryEntry &entry = listing->entries.emplace_back();
            strlcpy(entry.name, item->d_name, sizeof entry.name);
            entry.type = is_folder ? kEntryFolder : kEntryFile;
            entry.size = is_folder ? 0 : info.st_size;
        }
        errno = 0;
    }
    if (errno) return from_errno(errno, "OpenDirectory", path);
    // Android does not guarantee any order: this way it does not change from one run to another.
    std::sort(listing->entries.begin(), listing->entries.end(),
              [](auto &a, auto &b) { return strcmp(a.name, b.name) < 0; });
    std::lock_guard lock(state);
    *handle = listing.get();
    open_folders.emplace(*handle, std::move(listing));
    return kOk;
}

uint32_t hle__ZN2nn2fs13ReadDirectoryEPlPNS0_14DirectoryEntryENS0_15DirectoryHandleEl(
    int64_t *count, DirectoryEntry *entries, void *handle, int64_t capacity) {
    *count = 0;
    if (!handle) return invalid("ReadDirectory", "-", "the folder could not be opened");
    std::lock_guard lock(state);
    auto found = open_folders.find(handle);
    if (found == open_folders.end()) os_fatal("fs: ReadDirectory on a folder that is not open");
    Listing &listing = *found->second;
    int64_t left = listing.entries.size() - listing.next;
    *count = std::clamp<int64_t>(capacity, 0, left);
    std::copy_n(listing.entries.begin() + listing.next, *count, entries);
    listing.next += *count;
    return kOk;
}

uint32_t hle__ZN2nn2fs22GetDirectoryEntryCountEPlNS0_15DirectoryHandleE(int64_t *count, void *handle) {
    *count = 0;
    if (!handle) return invalid("GetDirectoryEntryCount", "-", "the folder could not be opened");
    std::lock_guard lock(state);
    auto found = open_folders.find(handle);
    if (found == open_folders.end()) os_fatal("fs: GetDirectoryEntryCount on a folder that is not open");
    *count = found->second->entries.size();
    return kOk;
}

void hle__ZN2nn2fs14CloseDirectoryENS0_15DirectoryHandleE(void *handle) {
    std::lock_guard lock(state);
    if (!handle) recomp_log("fs: CloseDirectory on a folder that could not be opened");
    else if (!open_folders.erase(handle)) os_fatal("fs: CloseDirectory on a folder that is not open");
}

// Cache storage. main only uses index 0.

uint32_t hle__ZN2nn2fs18CreateCacheStorageEill(int index, int64_t, int64_t) {
    std::string storage = cache_path("CreateCacheStorage", index);
    if (storage.empty()) return kOther;
    return storage_exists(storage) ? kExists : create_storage("CreateCacheStorage", storage);
}

uint32_t hle__ZN2nn2fs18DeleteCacheStorageEi(int index) {
    std::string storage = cache_path("DeleteCacheStorage", index);
    if (storage.empty()) return kOther;
    std::lock_guard lock(state);
    if (storage_mounted(storage)) return kLocked;
    if (!storage_exists(storage)) return kNotFound;
    std::error_code error;
    files::remove_all(storage, error);
    return error ? from_errno(error.value(), "DeleteCacheStorage", storage.c_str()) : kOk;
}

uint32_t hle__ZN2nn2fs20OpenCacheStorageListEPNS0_22CacheStorageListHandleE(void **handle) {
    *handle = nullptr;
    std::string folder = storage_path("OpenCacheStorageList", "cache");
    if (folder.empty()) return kOther;
    auto listing = std::make_unique<CacheListing>();
    std::error_code error;
    files::directory_iterator it(folder, error), end;
    while (!error && it != end) {
        std::string name = it->path().filename().string();
        bool number = name.size() < 9 && name.find_first_not_of("0123456789") == std::string::npos;
        if (number && storage_exists(it->path().string())) listing->indices.push_back(atoi(name.c_str()));
        it.increment(error);
    }
    // Without the folder there is none yet.
    if (error && error.value() != ENOENT) return from_errno(error.value(), "OpenCacheStorageList", folder.c_str());
    std::sort(listing->indices.begin(), listing->indices.end());
    std::lock_guard lock(state);
    *handle = listing.get();
    open_cache_lists.emplace(*handle, std::move(listing));
    return kOk;
}

uint32_t hle__ZN2nn2fs20ReadCacheStorageListEPiPNS0_16CacheStorageInfoENS0_22CacheStorageListHandleEi(
    int *count, CacheStorageInfo *infos, void *handle, int capacity) {
    std::lock_guard lock(state);
    auto found = open_cache_lists.find(handle);
    if (found == open_cache_lists.end()) os_fatal("fs: ReadCacheStorageList on a list that is not open");
    CacheListing &listing = *found->second;
    for (*count = 0; *count < capacity && listing.next < listing.indices.size(); ++*count)
        infos[*count] = {listing.indices[listing.next++], {}};
    return kOk;
}

void hle__ZN2nn2fs21CloseCacheStorageListENS0_22CacheStorageListHandleE(void *handle) {
    std::lock_guard lock(state);
    if (!open_cache_lists.erase(handle)) os_fatal("fs: CloseCacheStorageList on a list that is not open");
}

}  // extern "C"
