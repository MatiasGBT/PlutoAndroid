// Program of our own that uses nn::fs and fopen the way main does. run.py gives it a test
// RomFS and an empty data folder for each function.
#include "guest_libc.h"

namespace nn {
struct Result { uint32_t value; };
namespace account { struct Uid { uint64_t raw[2]; }; }
namespace fs {
struct FileHandle { void *p; };
struct DirectoryHandle { void *p; };
struct CacheStorageListHandle { void *p; };
struct CacheStorageInfo { int index, rest[7]; };
struct DirectoryEntry { char name[0x304]; int8_t type; int64_t size; };
struct WriteOption { int flags; };
enum DirectoryEntryType : int {};
Result QueryMountRomCacheSize(size_t *);
Result MountRom(const char *, void *, size_t);
Result EnsureSaveData(const account::Uid &);
Result MountSaveData(const char *, const account::Uid &);
Result MountCacheStorage(const char *, int);
void Unmount(const char *);
Result Commit(const char *);
void EnableGlobalFileDataCache(void *, size_t);
void DisableGlobalFileDataCache();
Result CreateFile(const char *, int64_t);
Result DeleteFile(const char *);
Result GetEntryType(DirectoryEntryType *, const char *);
Result OpenFile(FileHandle *, const char *, int);
void CloseFile(FileHandle);
Result GetFileSize(int64_t *, FileHandle);
Result ReadFile(FileHandle, int64_t, void *, size_t);
Result ReadFile(size_t *, FileHandle, int64_t, void *, size_t);
Result WriteFile(FileHandle, int64_t, const void *, size_t, const WriteOption &);
Result FlushFile(FileHandle);
Result CreateDirectory(const char *);
Result OpenDirectory(DirectoryHandle *, const char *, int);
Result ReadDirectory(int64_t *, DirectoryEntry *, DirectoryHandle, int64_t);
Result GetDirectoryEntryCount(int64_t *, DirectoryHandle);
void CloseDirectory(DirectoryHandle);
Result CreateCacheStorage(int, int64_t, int64_t);
Result DeleteCacheStorage(int);
Result OpenCacheStorageList(CacheStorageListHandle *);
Result ReadCacheStorageList(int *, CacheStorageInfo *, CacheStorageListHandle, int);
void CloseCacheStorageList(CacheStorageListHandle);
}  // namespace fs
}  // namespace nn

using namespace nn::fs;

extern "C" {
bool host_rename(const char *, const char *);
bool host_mkdir(const char *);
bool host_write(const char *, const char *);
bool host_exists(const char *);
void *fopen(const char *, const char *);
void *freopen(const char *, const char *, void *);
int fclose(void *);
size_t fread(void *, size_t, size_t, void *);
size_t fwrite(const void *, size_t, size_t, void *);
int *__errno_location();
}

static_assert(sizeof(DirectoryEntry) == 0x310);

// The same values main compares with.
constexpr uint32_t kNotFound = 0x202, kExists = 0x402, kLocked = 0xE02;
static const nn::account::Uid user = {{1, 2}};
static DirectoryEntry entries[8];

static bool is_error(nn::Result r) {
    return r.value && r.value != kNotFound && r.value != kExists && r.value != kLocked;
}
static bool mount_rom() { return !MountRom("Content", nullptr, 0).value; }
static bool mount_save() { return !EnsureSaveData(user).value && !MountSaveData("save", user).value; }

static bool put(const char *path, const char *text) {
    FileHandle file;
    size_t size = strlen(text);
    if (CreateFile(path, size).value || OpenFile(&file, path, 2).value) return false;
    bool ok = !WriteFile(file, 0, text, size, {1}).value && !FlushFile(file).value;
    CloseFile(file);
    return ok;
}

static bool has(const char *path, const char *text) {
    FileHandle file;
    char data[64] = {};
    size_t done = 0;
    if (OpenFile(&file, path, 1).value) return false;
    bool ok = !ReadFile(&done, file, 0, data, sizeof data - 1).value;
    CloseFile(file);
    return ok && done == strlen(text) && !strcmp(data, text);
}

EXPORT uint64_t check_rom_files() {
    Checks check;
    size_t size = 0;
    check(!QueryMountRomCacheSize(&size).value && size > 0);
    EnableGlobalFileDataCache(entries, sizeof entries);
    FileHandle file = {&file};
    check(is_error(OpenFile(&file, "Content:/a.txt", 1)) && !file.p);
    check(mount_rom() && is_error(MountRom("Content", nullptr, 0)));
    check(has("Content:/a.txt", "hill") && has("Content:/sub/./../sub//inner.txt", "inside"));

    check(OpenFile(&file, "Content:/none", 1).value == kNotFound && !file.p);
    CloseFile(file);  // main does this
    check(OpenFile(&file, "Content:/a.txt/none", 1).value == kNotFound);
    check(OpenFile(&file, "Content:/sub", 1).value == kNotFound);
    check(is_error(OpenFile(&file, "Content:/../rom/a.txt", 1)));
    check(is_error(OpenFile(&file, "Content:/a.txt", 2)) && is_error(CreateFile("Content:/x", 0)));
    check(is_error(DeleteFile("Content:/a.txt")) && is_error(Commit("Content")));

    check(!OpenFile(&file, "Content:/a.txt", 1).value);
    int64_t length = 0;
    check(!GetFileSize(&length, file).value && length == 4);
    char data[8] = {};
    size_t done = 99;
    check(!ReadFile(file, 1, data, 3).value && !memcmp(data, "ill", 4));
    check(is_error(ReadFile(file, 0, data, 5)));
    check(!ReadFile(&done, file, 2, data, 8).value && done == 2 && data[0] == 'l');
    check(!ReadFile(&done, file, 4, data, 8).value && done == 0);
    check(is_error(ReadFile(&done, file, 5, data, 1)) && done == 0);
    check(is_error(WriteFile(file, 0, "x", 1, {0})));
    FileHandle again;
    check(!OpenFile(&again, "Content:/a.txt", 1).value && again.p != file.p);
    CloseFile(again);
    CloseFile(file);

    Unmount("Content");
    Unmount("Content");
    check(is_error(OpenFile(&file, "Content:/a.txt", 1)));
    DisableGlobalFileDataCache();
    return check.failed;
}

// The button to save the log is added to the definition of the pause menu, and to nothing else.
EXPORT uint64_t check_pause_menu() {
    Checks check;
    if (!mount_rom()) return ~uint64_t{0};
    check(has("Content:/sub/Game/GUI/Platform/NX/Other.sjson", "GiveUpButton OffsetY = 62"));
    FileHandle file;
    static char data[1024];
    size_t done = 0;
    int64_t length = 0;
    if (OpenFile(&file, "Content:/sub/Game/GUI/Platform/NX/PauseScreen.sjson", 1).value) return ~uint64_t{0};
    check(!GetFileSize(&length, file).value && !ReadFile(&done, file, 0, data, sizeof data - 1).value);
    CloseFile(file);
    const char *added = "{\n    DisplaySettingsButton =\n    {\n      InheritFrom = \"DisplaySettingsButton\"\n      OffsetY = 54\n    }"
                        "\n    SaveLogButton =\n    {\n      InheritFrom = \"SettingsButton\"\n"
                        "      AttachTo = \"DisplaySettingsButton\"\n      OffsetY = 54\n    }"
                        "\n    GiveUpButton =\n    { AttachTo = \"SaveLogButton\" OffsetY = 64 }\n    Other = { OffsetY = 54 }\n}";
    check(length == static_cast<int64_t>(done) && !strcmp(data, added));
    Unmount("Content");
    return check.failed;
}

EXPORT uint64_t check_rom_folders() {
    Checks check;
    if (!mount_rom()) return ~uint64_t{0};
    DirectoryEntryType type = {};
    check(!GetEntryType(&type, "Content:/a.txt").value && type == 1);
    check(!GetEntryType(&type, "Content:/").value && type == 0);
    check(!GetEntryType(&type, "Content:/sub").value && type == 0);
    check(GetEntryType(&type, "Content:/none").value == kNotFound);

    DirectoryHandle folder;
    int64_t count = 0;
    check(!OpenDirectory(&folder, "Content:/", 2).value);
    check(!GetDirectoryEntryCount(&count, folder).value && count == 2);
    check(!ReadDirectory(&count, entries, folder, 1).value && count == 1);
    check(!strcmp(entries[0].name, "a.txt") && entries[0].type == 1 && entries[0].size == 4);
    check(!ReadDirectory(&count, entries, folder, 8).value && count == 1 && !strcmp(entries[0].name, "b.txt"));
    check(!ReadDirectory(&count, entries, folder, 8).value && count == 0);
    CloseDirectory(folder);
    check(!OpenDirectory(&folder, "Content:/", 1).value);
    check(!ReadDirectory(&count, entries, folder, 8).value && count == 1);
    check(!strcmp(entries[0].name, "sub") && entries[0].type == 0);
    CloseDirectory(folder);
    check(!OpenDirectory(&folder, "Content:/", 3).value);
    check(!GetDirectoryEntryCount(&count, folder).value && count == 3);
    CloseDirectory(folder);

    folder.p = &folder;
    check(OpenDirectory(&folder, "Content:/none", 1).value == kNotFound && !folder.p);
    count = 5;
    check(is_error(ReadDirectory(&count, entries, folder, 8)) && count == 0);
    CloseDirectory(folder);
    return check.failed;
}

EXPORT uint64_t check_save_files() {
    Checks check;
    check(MountSaveData("save", user).value == kNotFound);
    check(mount_save() && !EnsureSaveData(user).value);
    check(MountSaveData("other", user).value == kLocked);
    check(put("save:/one.sav", "12345") && has("save:/one.sav", "12345"));
    check(CreateFile("save:/one.sav", 0).value == kExists);
    check(CreateFile("save:/none/one.sav", 0).value == kNotFound);
    check(!CreateDirectory("save:/dir").value && CreateDirectory("save:/dir").value == kExists);
    check(CreateDirectory("save:/x/y").value == kNotFound);
    check(put("save:/dir/two.sav", "two"));

    FileHandle file, other;
    check(!CreateFile("save:/zeros", 6).value && !OpenFile(&file, "save:/zeros", 3).value);
    int64_t size = 0;
    check(!GetFileSize(&size, file).value && size == 6);
    char data[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    check(!ReadFile(file, 0, data, 6).value && !data[0] && !data[5] && data[6] == 1);
    check(is_error(WriteFile(file, 4, "abc", 3, {0})));
    check(!WriteFile(file, 4, "ab", 2, {1}).value);
    check(OpenFile(&other, "save:/zeros", 1).value == kLocked);
    check(OpenFile(&other, "save:/zeros", 2).value == kLocked);
    check(DeleteFile("save:/zeros").value == kLocked);
    CloseFile(file);

    // Mode 6, as when saving: write and grow, without reading.
    check(!OpenFile(&file, "save:/zeros", 6).value);
    size_t done;
    check(is_error(ReadFile(&done, file, 0, data, 1)));
    check(!WriteFile(file, 6, "cd", 2, {0}).value && !GetFileSize(&size, file).value && size == 8);
    CloseFile(file);
    check(!DeleteFile("save:/zeros").value && DeleteFile("save:/zeros").value == kNotFound);
    check(DeleteFile("save:/dir").value == kNotFound);
    return check.failed;
}

EXPORT uint64_t check_commit() {
    Checks check;
    if (!mount_save()) return ~uint64_t{0};
    check(!CreateDirectory("save:/dir").value && put("save:/dir/a", "old") && put("save:/b", "stays"));
    check(!Commit("save").value && !Commit("save").value);
    check(is_error(Commit("none")));
    // What is not committed is lost, deletions too.
    check(!DeleteFile("save:/dir/a").value && put("save:/dir/a", "new") && !DeleteFile("save:/b").value);
    Unmount("save");
    check(mount_save() && has("save:/dir/a", "old") && has("save:/b", "stays"));
    // What is committed stays, deletions too.
    check(!DeleteFile("save:/dir/a").value && put("save:/dir/a", "new") && !DeleteFile("save:/b").value);
    check(!Commit("save").value);
    Unmount("save");
    FileHandle file;
    check(mount_save() && has("save:/dir/a", "new") && OpenFile(&file, "save:/b", 1).value == kNotFound);
    check(!host_exists("save/next") && !host_exists("save/next.tmp"));
    return check.failed;
}

EXPORT uint64_t check_interrupted_commit() {
    Checks check;
    if (!mount_save() || !put("save:/a", "one") || Commit("save").value) return ~uint64_t{0};
    Unmount("save");
    // Cut during the copy: the previous one counts.
    check(host_mkdir("save/next.tmp") && host_write("save/next.tmp/a", "half way"));
    check(mount_save() && has("save:/a", "one") && !host_exists("save/next.tmp"));
    Unmount("save");
    // Cut with the copy complete: the new one counts, whether the previous one is there or not.
    check(host_mkdir("save/next") && host_write("save/next/a", "two"));
    check(mount_save() && has("save:/a", "two") && !host_exists("save/next"));
    Unmount("save");
    check(host_rename("save/committed", "save/next"));
    check(mount_save() && has("save:/a", "two") && host_exists("save/committed/a"));
    return check.failed;
}

EXPORT uint64_t check_cache_storage() {
    Checks check;
    CacheStorageListHandle list;
    CacheStorageInfo info[2] = {{7, {}}, {7, {}}};
    int count = 9;
    check(!OpenCacheStorageList(&list).value);
    check(!ReadCacheStorageList(&count, info, list, 1).value && count == 0);
    CloseCacheStorageList(list);
    check(MountCacheStorage("cache", 0).value == kNotFound);
    check(!CreateCacheStorage(0, 1 << 20, 1 << 20).value && CreateCacheStorage(0, 1, 1).value == kExists);
    check(!OpenCacheStorageList(&list).value);
    check(!ReadCacheStorageList(&count, info, list, 2).value && count == 1 && info[0].index == 0);
    check(!ReadCacheStorageList(&count, info, list, 2).value && count == 0);
    CloseCacheStorageList(list);
    // main uses this error to know that it has to unmount the other name.
    check(!MountCacheStorage("cache", 0).value && MountCacheStorage("other", 0).value == kLocked);
    check(put("cache:/x.dat", "x") && !Commit("cache").value);
    check(DeleteCacheStorage(0).value == kLocked);
    Unmount("cache");
    check(!MountCacheStorage("other", 0).value && has("other:/x.dat", "x"));
    Unmount("other");
    check(!DeleteCacheStorage(0).value && DeleteCacheStorage(0).value == kNotFound);
    return check.failed;
}

EXPORT uint64_t check_stdio() {
    Checks check;
    if (!mount_rom() || !mount_save()) return ~uint64_t{0};
    char data[8] = {};
    void *file = fopen("Content:/a.txt", "rb");
    check(file && fread(data, 1, 8, file) == 4 && !memcmp(data, "hill", 4));
    file = file ? freopen("Content:/b.txt", "rb", file) : nullptr;
    check(file && fread(data, 1, 8, file) == 7 && data[0] == 's');
    if (file) fclose(file);
    check(!fopen("Content:/none", "r") && *__errno_location() == 2);
    check(!fopen("none:/a.txt", "r") && *__errno_location() == 2);
    check(!fopen("Content:/a.txt", "wb") && *__errno_location() == 30);
    file = fopen("save:/c", "wb");
    check(file && fwrite("ccc", 1, 3, file) == 3);
    if (file) fclose(file);
    check(!Commit("save").value);
    Unmount("save");
    check(mount_save() && has("save:/c", "ccc"));
    return check.failed;
}

// run.py runs them in two processes, one after the other, with the same data folder.
EXPORT uint64_t restart_first() {
    Checks check;
    check(mount_save() && put("save:/a", "firm") && !Commit("save").value);
    check(!DeleteFile("save:/a").value && put("save:/b", "lost"));
    return check.failed;
}
EXPORT uint64_t restart_second() {
    Checks check;
    FileHandle file;
    check(mount_save() && has("save:/a", "firm") && OpenFile(&file, "save:/b", 1).value == kNotFound);
    return check.failed;
}

EXPORT uint64_t abort_closed_file() {
    FileHandle file;
    if (!mount_rom() || OpenFile(&file, "Content:/a.txt", 1).value) return 1;
    CloseFile(file);
    int64_t size;
    GetFileSize(&size, file);
    return 0;
}
