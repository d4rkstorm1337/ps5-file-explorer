// PS5 File Explorer - real POSIX filesystem layer and background operations.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fs/explorer_fs.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <utime.h>
#include <unistd.h>

namespace hui::fsx
{
namespace
{
bool ends_with_ci(const std::string &name, const char *suffix)
{
    const std::size_t n = std::strlen(suffix);
    if (name.size() < n + 2 || name[name.size() - n - 1] != '.')
        return false;
    const std::size_t at = name.size() - n;
    for (std::size_t i = 0; i < n; ++i)
    {
        char a = name[at + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z')
            a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z')
            b = static_cast<char>(b - 'A' + 'a');
        if (a != b)
            return false;
    }
    return true;
}

std::string errno_text()
{
    return std::strerror(errno);
}

bool valid_name(const std::string &name)
{
    if (name.empty() || name == "." || name == "..")
        return false;
    if (name.find('/') != std::string::npos)
        return false;
    if (name.size() > 255)
        return false;
    return true;
}

void add_place(std::vector<Place> &out, const std::string &path, const char *name, bool removable,
               bool drive)
{
    if (access(path.c_str(), R_OK | X_OK) != 0)
        return;
    for (const Place &known : out)
    {
        if (known.path == path)
            return;
    }
    out.push_back({path, name, removable, drive});
}

// ---- worker helpers -------------------------------------------------------

struct Worker
{
    std::mutex *mutex = nullptr;
    JobProgress *progress = nullptr;
    std::atomic<bool> *cancel = nullptr;

    bool stopped() const
    {
        return cancel->load();
    }

    void update(const std::function<void(JobProgress &)> &edit)
    {
        std::lock_guard<std::mutex> lock(*mutex);
        edit(*progress);
    }

    void current(const std::string &path)
    {
        update([&](JobProgress &p) { p.current = path; });
    }

    void fail(const std::string &message)
    {
        update([&](JobProgress &p)
               {
                   if (p.error.empty())
                       p.error = message;
               });
    }
};

void stat_tree(const std::string &path, TreeStats &stats, int depth)
{
    if (depth > 64)
        return;
    struct stat st
    {
    };
    if (lstat(path.c_str(), &st) != 0)
        return;
    if (S_ISDIR(st.st_mode))
    {
        stats.folders += 1;
        DIR *dir = opendir(path.c_str());
        if (dir == nullptr)
            return;
        for (;;)
        {
            struct dirent *entry = readdir(dir);
            if (entry == nullptr)
                break;
            if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0)
                continue;
            stat_tree(join_path(path, entry->d_name), stats, depth + 1);
        }
        closedir(dir);
    }
    else if (S_ISLNK(st.st_mode))
    {
        stats.files += 1;
    }
    else
    {
        stats.files += 1;
        stats.bytes += static_cast<std::uint64_t>(st.st_size > 0 ? st.st_size : 0);
    }
}

bool remove_raw(const std::string &path, int depth)
{
    if (depth > 64)
        return false;
    struct stat st
    {
    };
    if (lstat(path.c_str(), &st) != 0)
        return errno == ENOENT;
    if (!S_ISDIR(st.st_mode))
        return unlink(path.c_str()) == 0 || errno == ENOENT;
    DIR *dir = opendir(path.c_str());
    if (dir == nullptr)
        return false;
    bool ok = true;
    for (;;)
    {
        struct dirent *entry = readdir(dir);
        if (entry == nullptr)
            break;
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0)
            continue;
        if (!remove_raw(join_path(path, entry->d_name), depth + 1))
            ok = false;
    }
    closedir(dir);
    if (!ok)
        return false;
    return rmdir(path.c_str()) == 0 || errno == ENOENT;
}

bool remove_tracked(Worker &worker, const std::string &path, int depth)
{
    if (depth > 64)
        return false;
    if (worker.stopped())
        return false;
    struct stat st
    {
    };
    if (lstat(path.c_str(), &st) != 0)
        return errno == ENOENT;
    if (S_ISDIR(st.st_mode))
    {
        DIR *dir = opendir(path.c_str());
        if (dir == nullptr)
        {
            worker.fail(path + " : " + errno_text());
            return false;
        }
        bool ok = true;
        for (;;)
        {
            struct dirent *entry = readdir(dir);
            if (entry == nullptr)
                break;
            if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0)
                continue;
            if (!remove_tracked(worker, join_path(path, entry->d_name), depth + 1))
                ok = false;
        }
        closedir(dir);
        if (!ok)
            return false;
        worker.current(path);
        if (rmdir(path.c_str()) != 0)
        {
            worker.fail(path + " : " + errno_text());
            return false;
        }
        worker.update([&](JobProgress &p) { p.items_done += 1; });
        return true;
    }
    std::uint64_t bytes = static_cast<std::uint64_t>(st.st_size > 0 ? st.st_size : 0);
    worker.current(path);
    if (unlink(path.c_str()) != 0)
    {
        worker.fail(path + " : " + errno_text());
        return false;
    }
    worker.update(
        [&](JobProgress &p)
        {
            p.bytes_done += bytes;
            p.items_done += 1;
        });
    return true;
}

bool copy_file(Worker &worker, const std::string &src, const std::string &dst,
               const struct stat &st)
{
    const int in = open(src.c_str(), O_RDONLY);
    if (in < 0)
    {
        worker.fail(src + " : " + errno_text());
        return false;
    }
    const int mode = static_cast<int>(st.st_mode & 0777);
    const int out = open(dst.c_str(), O_WRONLY | O_CREAT | O_EXCL, mode != 0 ? mode : 0644);
    if (out < 0)
    {
        const std::string reason = errno_text();
        close(in);
        worker.fail(dst + " : " + reason);
        return false;
    }
    char buffer[16 * 1024];
    bool ok = true;
    for (;;)
    {
        if (worker.stopped())
        {
            ok = false;
            break;
        }
        const ssize_t got = read(in, buffer, sizeof(buffer));
        if (got < 0)
        {
            if (errno == EINTR)
                continue;
            worker.fail(src + " : " + errno_text());
            ok = false;
            break;
        }
        if (got == 0)
            break;
        ssize_t written = 0;
        while (written < got)
        {
            const ssize_t put = write(out, buffer + written, static_cast<std::size_t>(got - written));
            if (put < 0)
            {
                if (errno == EINTR)
                    continue;
                worker.fail(dst + " : " + errno_text());
                ok = false;
                break;
            }
            written += put;
        }
        if (!ok)
            break;
        worker.update([&](JobProgress &p)
                      { p.bytes_done += static_cast<std::uint64_t>(written); });
    }
    if (close(out) != 0 && ok)
    {
        worker.fail(dst + " : " + errno_text());
        ok = false;
    }
    close(in);
    if (ok)
    {
        struct utimbuf times;
        times.actime = st.st_atime;
        times.modtime = st.st_mtime;
        (void)utime(dst.c_str(), &times);
    }
    return ok;
}

bool copy_tracked(Worker &worker, const std::string &src, const std::string &dst, int depth)
{
    if (depth > 64)
    {
        worker.fail("Arborescence trop profonde : " + src);
        return false;
    }
    if (worker.stopped())
        return false;
    struct stat st
    {
    };
    if (lstat(src.c_str(), &st) != 0)
    {
        worker.fail(src + " : " + errno_text());
        return false;
    }
    worker.current(src);
    if (S_ISLNK(st.st_mode))
    {
        char target[4096];
        const ssize_t count = readlink(src.c_str(), target, sizeof(target) - 1);
        if (count < 0)
        {
            worker.fail(src + " : " + errno_text());
            return false;
        }
        target[count] = '\0';
        if (symlink(target, dst.c_str()) != 0)
        {
            worker.fail(dst + " : " + errno_text());
            return false;
        }
        worker.update([&](JobProgress &p) { p.items_done += 1; });
        return true;
    }
    if (S_ISDIR(st.st_mode))
    {
        const int mode = static_cast<int>(st.st_mode & 0777);
        if (mkdir(dst.c_str(), mode != 0 ? (mode | 0700) : 0755) != 0)
        {
            worker.fail(dst + " : " + errno_text());
            return false;
        }
        DIR *dir = opendir(src.c_str());
        if (dir == nullptr)
        {
            worker.fail(src + " : " + errno_text());
            return false;
        }
        bool ok = true;
        for (;;)
        {
            struct dirent *entry = readdir(dir);
            if (entry == nullptr)
                break;
            if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0)
                continue;
            if (!copy_tracked(worker, join_path(src, entry->d_name), join_path(dst, entry->d_name),
                              depth + 1))
            {
                ok = false;
                break;
            }
        }
        closedir(dir);
        if (!ok)
            return false;
        if (chmod(dst.c_str(), mode != 0 ? mode : 0755) != 0)
        {
            // A read-only mode can be refused on some targets; the copy is still valid.
        }
        struct utimbuf times;
        times.actime = st.st_atime;
        times.modtime = st.st_mtime;
        (void)utime(dst.c_str(), &times);
        worker.update([&](JobProgress &p) { p.items_done += 1; });
        return true;
    }
    if (!S_ISREG(st.st_mode))
    {
        // Device nodes, fifos and sockets are not copied.
        worker.update([&](JobProgress &p) { p.items_done += 1; });
        return true;
    }
    if (!copy_file(worker, src, dst, st))
        return false;
    worker.update([&](JobProgress &p) { p.items_done += 1; });
    return true;
}

} // namespace

Kind classify(const std::string &name, bool dir)
{
    if (dir)
        return Kind::folder;
    static const char *kImages[] = {"png", "jpg", "jpeg", "webp", "gif", "bmp",
                                    "tif", "tiff", "heic", "heif", "avif"};
    static const char *kMusic[] = {"mp3", "ogg", "oga", "flac", "wav", "opus", "m4a", "aac", "wma"};
    static const char *kVideo[] = {"mp4", "mkv", "mov", "avi", "webm", "m4v", "ts", "m2ts"};
    static const char *kArchive[] = {"zip", "rar", "7z", "tar", "gz", "bz2", "xz", "tgz", "zst"};
    static const char *kSave[] = {"sav", "save"};
    static const char *kText[] = {"txt", "md", "log", "ini", "cfg", "conf", "json", "xml",
                                  "yaml", "yml", "csv", "sfo", "lua", "py", "sh", "bat"};
    static const char *kApp[] = {"pkg", "elf", "bin", "self", "prx", "sprx", "exe"};
    for (const char *ext : kImages)
        if (ends_with_ci(name, ext))
            return Kind::image;
    for (const char *ext : kMusic)
        if (ends_with_ci(name, ext))
            return Kind::music;
    for (const char *ext : kVideo)
        if (ends_with_ci(name, ext))
            return Kind::video;
    for (const char *ext : kArchive)
        if (ends_with_ci(name, ext))
            return Kind::archive;
    for (const char *ext : kSave)
        if (ends_with_ci(name, ext))
            return Kind::save;
    for (const char *ext : kText)
        if (ends_with_ci(name, ext))
            return Kind::text;
    for (const char *ext : kApp)
        if (ends_with_ci(name, ext))
            return Kind::app;
    return Kind::other;
}

const char *kind_label(Kind kind)
{
    static const char *kLabels[kKinds] = {"Dossier", "Image", "Audio", "Vidéo", "Archive",
                                          "Sauvegarde", "Texte", "Application", "Fichier"};
    return kLabels[static_cast<int>(kind)];
}

std::string normalize_path(const std::string &path)
{
    if (path.empty())
        return "/";
    std::vector<std::string> parts;
    std::size_t at = 0;
    while (at < path.size())
    {
        while (at < path.size() && path[at] == '/')
            ++at;
        std::size_t end = at;
        while (end < path.size() && path[end] != '/')
            ++end;
        if (end > at)
        {
            const std::string piece = path.substr(at, end - at);
            if (piece == ".")
            {
            }
            else if (piece == "..")
            {
                if (!parts.empty())
                    parts.pop_back();
            }
            else
            {
                parts.push_back(piece);
            }
        }
        at = end;
    }
    std::string out;
    for (const std::string &piece : parts)
    {
        out += '/';
        out += piece;
    }
    return out.empty() ? "/" : out;
}

std::string parent_path(const std::string &path)
{
    const std::string clean = normalize_path(path);
    if (clean == "/")
        return "/";
    const std::size_t slash = clean.rfind('/');
    if (slash == std::string::npos || slash == 0)
        return "/";
    return clean.substr(0, slash);
}

std::string base_name(const std::string &path)
{
    const std::string clean = normalize_path(path);
    if (clean == "/")
        return "/";
    const std::size_t slash = clean.rfind('/');
    return slash == std::string::npos ? clean : clean.substr(slash + 1);
}

std::string join_path(const std::string &dir, const std::string &name)
{
    const std::string base = normalize_path(dir);
    if (base == "/")
        return "/" + name;
    return base + "/" + name;
}

bool is_inside(const std::string &child, const std::string &parent)
{
    const std::string a = normalize_path(child);
    const std::string b = normalize_path(parent);
    if (b == "/")
        return true;
    if (a == b)
        return true;
    return a.size() > b.size() && a.compare(0, b.size(), b) == 0 && a[b.size()] == '/';
}

bool exists(const std::string &path)
{
    struct stat st
    {
    };
    return lstat(path.c_str(), &st) == 0;
}

bool path_is_dir(const std::string &path)
{
    struct stat st
    {
    };
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::vector<Place> discover_places()
{
    std::vector<Place> places;
#ifdef __PROSPERO__
    add_place(places, "/data", "Stockage interne", false, true);
    add_place(places, "/", "Racine PS5", false, true);
    add_place(places, "/user", "Utilisateur", false, false);
    add_place(places, "/user/home", "Sauvegardes utilisateur", false, false);
    for (int i = 0; i < 8; ++i)
    {
        char path[32];
        char name[32];
        std::snprintf(path, sizeof(path), "/mnt/usb%d", i);
        std::snprintf(name, sizeof(name), "Clé USB %d", i + 1);
        add_place(places, path, name, true, true);
    }
    for (int i = 0; i < 8; ++i)
    {
        char path[32];
        char name[32];
        std::snprintf(path, sizeof(path), "/mnt/ext%d", i);
        std::snprintf(name, sizeof(name), "Disque externe %d", i + 1);
        add_place(places, path, name, true, true);
    }
    add_place(places, "/download0", "Zone application", false, false);
    add_place(places, "/app0", "Application", false, false);
#else
    if (const char *root = std::getenv("PS5_EXPLORER_ROOT"))
    {
        if (root[0] != '\0')
            add_place(places, normalize_path(root), "Dossier de test", false, true);
    }
    if (places.empty())
    {
        if (const char *home = std::getenv("HOME"))
            add_place(places, normalize_path(home), "Dossier personnel", false, true);
    }
    if (const char *roots = std::getenv("PS5_EXPLORER_ROOTS"))
    {
        std::string list = roots;
        std::size_t at = 0;
        while (at < list.size())
        {
            const std::size_t colon = list.find(':', at);
            const std::string part = list.substr(at, colon == std::string::npos ? std::string::npos
                                                                                 : colon - at);
            if (!part.empty())
            {
                add_place(places, normalize_path(part), base_name(part).c_str(), true, true);
                if (!places.empty())
                    places.back().name = base_name(part);
            }
            if (colon == std::string::npos)
                break;
            at = colon + 1;
        }
    }
#endif
    return places;
}

#ifdef __PROSPERO__
namespace
{
bool space_from_result_file(const std::string &path, SpaceInfo &out)
{
    static const char *kCandidates[] = {
        "/download0/hui/space.txt",
        "/mnt/sandbox/PPSA99012_000/download0/hui/space.txt",
        "/data/dark-explorer-space.txt",
    };
    std::size_t best_length = 0;
    bool found = false;
    SpaceInfo best;
    for (const char *candidate : kCandidates)
    {
        std::FILE *file = std::fopen(candidate, "r");
        if (file == nullptr)
            continue;
        char line[384];
        while (std::fgets(line, sizeof(line), file) != nullptr)
        {
            char entry[256];
            unsigned long long free_bytes = 0;
            unsigned long long total_bytes = 0;
            if (std::sscanf(line, "%255s %llu %llu", entry, &free_bytes, &total_bytes) != 3 ||
                total_bytes == 0)
                continue;
            const std::size_t length = std::strlen(entry);
            const bool matches =
                path == entry ||
                (length == 1 && entry[0] == '/') ||
                (path.size() > length && path.compare(0, length, entry) == 0 &&
                 path[length] == '/');
            if (!matches || length < best_length)
                continue;
            best_length = length;
            best.free = static_cast<std::uint64_t>(free_bytes);
            best.total = static_cast<std::uint64_t>(total_bytes);
            best.ok = true;
            found = true;
        }
        std::fclose(file);
        if (found)
            break;
    }
    if (found)
        out = best;
    return found;
}
} // namespace
#endif

SpaceInfo space_info(const std::string &path)
{
    SpaceInfo info;
#ifdef __PROSPERO__
    // The helper payload (space_helper.elf, launched through elfldr) writes
    // PATH FREE TOTAL lines; the app just reads the result file. Direct
    // statvfs/statfs calls crash the native app on firmware 4.xx.
    (void)space_from_result_file(path, info);
#else
    struct statvfs st
    {
    };
    if (statvfs(path.c_str(), &st) != 0)
        return info;
    info.total = static_cast<std::uint64_t>(st.f_blocks) * static_cast<std::uint64_t>(st.f_frsize);
    info.free = static_cast<std::uint64_t>(st.f_bavail) * static_cast<std::uint64_t>(st.f_frsize);
    info.ok = true;
#endif
    return info;
}

bool list_dir(const std::string &path, std::vector<Entry> &out, std::string &error)
{
    out.clear();
    error.clear();
    DIR *dir = opendir(path.c_str());
    if (dir == nullptr)
    {
        error = "Impossible d'ouvrir le dossier : " + errno_text();
        return false;
    }
    for (;;)
    {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (item == nullptr)
            break;
        if (std::strcmp(item->d_name, ".") == 0 || std::strcmp(item->d_name, "..") == 0)
            continue;
        Entry entry;
        entry.name = item->d_name;
        entry.path = join_path(path, entry.name);
        struct stat st
        {
        };
        if (lstat(entry.path.c_str(), &st) != 0)
            continue;
        entry.dir = S_ISDIR(st.st_mode);
        entry.symlink = S_ISLNK(st.st_mode);
        entry.size = static_cast<std::uint64_t>(st.st_size > 0 ? st.st_size : 0);
        entry.mtime = static_cast<std::int64_t>(st.st_mtime);
        entry.kind = classify(entry.name, entry.dir);
        out.push_back(std::move(entry));
    }
    closedir(dir);
    std::sort(out.begin(), out.end(),
              [](const Entry &a, const Entry &b)
              {
                  if (a.dir != b.dir)
                      return a.dir;
                  std::size_t i = 0;
                  const std::size_t count = std::min(a.name.size(), b.name.size());
                  while (i < count)
                  {
                      const unsigned char ca = static_cast<unsigned char>(a.name[i]);
                      const unsigned char cb = static_cast<unsigned char>(b.name[i]);
                      const unsigned char la = (ca >= 'A' && ca <= 'Z') ? ca + 32 : ca;
                      const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? cb + 32 : cb;
                      if (la != lb)
                          return la < lb;
                      ++i;
                  }
                  if (a.name.size() != b.name.size())
                      return a.name.size() < b.name.size();
                  return a.name < b.name;
              });
    return true;
}

bool stat_entry(const std::string &path, Entry &out, std::string &error)
{
    error.clear();
    struct stat st
    {
    };
    if (lstat(path.c_str(), &st) != 0)
    {
        error = errno_text();
        return false;
    }
    out.name = base_name(path);
    out.path = normalize_path(path);
    out.dir = S_ISDIR(st.st_mode);
    out.symlink = S_ISLNK(st.st_mode);
    out.size = static_cast<std::uint64_t>(st.st_size > 0 ? st.st_size : 0);
    out.mtime = static_cast<std::int64_t>(st.st_mtime);
    out.kind = classify(out.name, out.dir);
    return true;
}

std::string unique_destination(const std::string &dir, const std::string &name, bool is_dir)
{
    if (!exists(join_path(dir, name)))
        return name;
    std::string stem = name;
    std::string extension;
    if (!is_dir)
    {
        const std::size_t dot = name.rfind('.');
        if (dot != std::string::npos && dot > 0)
        {
            stem = name.substr(0, dot);
            extension = name.substr(dot);
        }
    }
    for (int n = 2; n < 10000; ++n)
    {
        const std::string candidate = stem + " (" + std::to_string(n) + ")" + extension;
        if (!exists(join_path(dir, candidate)))
            return candidate;
    }
    return name;
}

bool make_directory(const std::string &dir, const std::string &name, std::string &out_path,
                    std::string &error)
{
    error.clear();
    if (!valid_name(name))
    {
        error = "Nom de dossier invalide";
        return false;
    }
    const std::string path = join_path(dir, name);
    if (exists(path))
    {
        error = "Ce nom existe déjà";
        return false;
    }
    if (mkdir(path.c_str(), 0755) != 0)
    {
        error = "Création impossible : " + errno_text();
        return false;
    }
    out_path = path;
    return true;
}

bool rename_entry(const std::string &source, const std::string &new_name, std::string &out_path,
                  std::string &error)
{
    error.clear();
    if (!valid_name(new_name))
    {
        error = "Nom invalide";
        return false;
    }
    const std::string clean = normalize_path(source);
    const std::string dst = join_path(parent_path(clean), new_name);
    if (dst == clean)
    {
        out_path = dst;
        return true;
    }
    if (exists(dst))
    {
        error = "Ce nom existe déjà";
        return false;
    }
    if (rename(clean.c_str(), dst.c_str()) != 0)
    {
        error = "Renommage impossible : " + errno_text();
        return false;
    }
    out_path = dst;
    return true;
}

void tree_stats(const std::string &path, TreeStats &stats)
{
    stat_tree(path, stats, 0);
}

std::string destination_problem(const std::vector<std::string> &sources, bool move,
                                const std::string &dest_dir)
{
    if (sources.empty())
        return "Aucun élément sélectionné";
    if (!path_is_dir(dest_dir))
        return "Le dossier de destination n'existe plus";
    for (const std::string &source : sources)
    {
        const std::string clean = normalize_path(source);
        if (!exists(clean))
            return "Un élément source n'existe plus";
        if (is_inside(dest_dir, clean))
            return "Un dossier ne peut pas être copié dans lui-même";
        if (move && parent_path(clean) == normalize_path(dest_dir))
            return "Les éléments sont déjà dans ce dossier";
    }
    return {};
}

Job::~Job()
{
    cancel();
    if (worker_started_)
    {
        (void)pthread_join(worker_, nullptr);
        worker_started_ = false;
    }
}

bool Job::start(JobType type, std::vector<std::string> sources, const std::string &dest_dir)
{
    if (sources.empty())
        return false;
    if (type == JobType::remove)
    {
        for (const std::string &source : sources)
        {
            if (!exists(source) || normalize_path(source) == "/")
                return false;
        }
    }
    else if (!destination_problem(sources, type == JobType::move, dest_dir).empty())
    {
        return false;
    }
    cancel();
    if (worker_started_)
    {
        (void)pthread_join(worker_, nullptr);
        worker_started_ = false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        progress_ = {};
        progress_.active = true;
        progress_.type = type;
        progress_.destination = dest_dir;
        if (type == JobType::move)
        {
            progress_.title = sources.size() == 1 ? "Déplacement de 1 élément"
                                                  : "Déplacement de " + std::to_string(sources.size()) +
                                                        " éléments";
        }
        else if (type == JobType::copy)
        {
            progress_.title = sources.size() == 1 ? "Copie de 1 élément"
                                                  : "Copie de " + std::to_string(sources.size()) +
                                                        " éléments";
        }
        else
        {
            progress_.title = sources.size() == 1 ? "Suppression de 1 élément"
                                                  : "Suppression de " + std::to_string(sources.size()) +
                                                        " éléments";
        }
    }
    cancel_.store(false);
    job_type_ = type;
    job_sources_ = std::move(sources);
    job_dest_ = dest_dir;
    // The native app's default thread stack is too small for recursive copies
    // and the copy buffer on firmware 4.xx: reserve 1 MiB explicitly.
    pthread_attr_t attributes;
    if (pthread_attr_init(&attributes) != 0)
        return false;
    (void)pthread_attr_setstacksize(&attributes, 1024 * 1024);
    const int created = pthread_create(&worker_, &attributes, &Job::thread_entry, this);
    (void)pthread_attr_destroy(&attributes);
    if (created != 0)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        progress_.done = true;
        progress_.active = false;
        progress_.failed = true;
        progress_.error = "Impossible de démarrer le thread de copie";
        return false;
    }
    worker_started_ = true;
    return true;
}

void Job::cancel()
{
    cancel_.store(true);
}

JobProgress Job::snapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return progress_;
}

bool Job::finished() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return progress_.done;
}

void Job::reap()
{
    if (worker_started_)
    {
        (void)pthread_join(worker_, nullptr);
        worker_started_ = false;
    }
}

void Job::set_error(const std::string &message)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (progress_.error.empty())
        progress_.error = message;
}

void *Job::thread_entry(void *self)
{
    static_cast<Job *>(self)->run();
    return nullptr;
}

void Job::run()
{
    const JobType type = job_type_;
    const std::vector<std::string> &sources = job_sources_;
    const std::string &dest_dir = job_dest_;
    Worker worker;
    worker.mutex = &mutex_;
    worker.progress = &progress_;
    worker.cancel = &cancel_;

    // Measure first so the progress bar and the item counter are honest.
    TreeStats total;
    for (const std::string &source : sources)
        stat_tree(normalize_path(source), total, 0);
    worker.update(
        [&](JobProgress &p)
        {
            p.bytes_total = total.bytes;
            p.items_total = total.files + total.folders;
            p.current = "Analyse...";
        });

    if (type == JobType::remove)
    {
        for (const std::string &source : sources)
        {
            if (worker.stopped() || !remove_tracked(worker, normalize_path(source), 0))
                break;
        }
    }
    else
    {
        for (const std::string &source : sources)
        {
            if (worker.stopped())
                break;
            const std::string clean = normalize_path(source);
            struct stat st
            {
            };
            if (lstat(clean.c_str(), &st) != 0)
            {
                worker.fail(clean + " : " + errno_text());
                break;
            }
            const bool is_dir = S_ISDIR(st.st_mode);
            const std::string name = unique_destination(dest_dir, base_name(clean), is_dir);
            const std::string dst = join_path(dest_dir, name);
            if (type == JobType::move)
            {
                if (rename(clean.c_str(), dst.c_str()) == 0)
                {
                    TreeStats moved;
                    stat_tree(dst, moved, 0);
                    const std::uint64_t bytes = moved.bytes;
                    const std::uint64_t items = moved.files + moved.folders;
                    worker.update(
                        [&](JobProgress &p)
                        {
                            p.bytes_done += bytes;
                            p.items_done += items;
                            p.current = name;
                        });
                    continue;
                }
                if (errno != EXDEV)
                {
                    worker.fail(clean + " : " + errno_text());
                    break;
                }
                // Different filesystem: copy then delete the source.
                if (!copy_tracked(worker, clean, dst, 0))
                {
                    remove_raw(dst, 0);
                    break;
                }
                if (!remove_raw(clean, 0))
                {
                    worker.fail(clean + " : " + errno_text());
                    remove_raw(dst, 0);
                    break;
                }
            }
            else if (!copy_tracked(worker, clean, dst, 0))
            {
                remove_raw(dst, 0);
                break;
            }
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    progress_.done = true;
    progress_.active = false;
    progress_.cancelled = cancel_.load();
    progress_.failed = !progress_.cancelled && !progress_.error.empty();
}
} // namespace hui::fsx
