#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <stdio.h>
namespace Exported {
    #include <String, std/string.hqc>
}
namespace Filesystem {
    class Path;
    Path getCwd();
    type DateTime = addr_t;
    enum FileType {
        Unknown;
        File;
        Directory;
        Symlink;
        Other;
    }
    struct FileStatus {
        FileType filetype;
        addr_t size;
        addr_t created;
        addr_t accessed;
        addr_t modified;
        short int permissions;
        bool exists;
    }
    class Path {
        String::Str path;
        Path(String::Str path) {
            this->path = path;
        }
        Path(char *str, addr_t len) {
            this->path = String::Str(str, len);
        }
        Path operator/(String::Str other) {
            if (this->path.isEmpty()) {
                return Path(other);
            }
            if (other.isEmpty()) {
                return Path(this->path);
            }
            if (this->path[this->path.len() - 1] == '/') {
                if (other[0] == '/') {
                    return Path(this->path + other.subView(1, other.len() - 1).data);
                }
                return Path(this->path + other);
            }
            if (other[0] == '/') {
                return Path(this->path + other);
            }
            String::Str temp = this->path + "/";
            String::Str full = temp + other;
            temp._destroy();
            return Path(full);
        }
        Path operator/(Path other) {
            return (*this) / other.path;
        }
        Path& operator=(Path other) {
            this->path = other.path;
            return *this;
        }
        Path& operator=(String::Str other) {
            this->path = other;
            return *this;
        }
        String::Str toString() {
            return this->path;
        }
        char *c_str() {
            return this->path.c_str();
        }
        bool isEmpty() {
            return this->path.isEmpty();
        }
        bool isAbsolute() {
            if (this->path.isEmpty()) {
                return false;
            }
            return this->path[0] == '/';
        }
        bool isRelative() {
            return !this->isAbsolute();
        }
        Path parent() {
            if (this->path.isEmpty()) {
                return Path(".");
            }
            int end = this->path.len() - 1;
            while (end > 0 && this->path[end] == '/') {
                end--;
            }
            while (end >= 0 && this->path[end] != '/') {
                end--;
            }
            if (end < 0) {
                return Path(".");
            }
            if (end == 0) {
                return Path("/");
            }
            return Path(this->path.substr(0, end));
        }
        String::Str filename() {
            if (this->path.len() == 0) {
                return "";
            }
            int end = this->path.len() - 1;
            while (end >= 0 && this->path[end] == '/') {
                end--;
            }
            if (end < 0) {
                return "";
            }
            int start = end;
            while (start >= 0 && this->path[start] != '/') {
                start--;
            }
            return this->path.substr(start + 1, end - start);
        }
        String::Str extension() {
            String::Str name = this->filename();
            if (name.isEmpty()) {
                return "";
            }
            int dot = name.len() - 1;
            while (dot >= 0 && name[dot] != '.') {
                dot--;
            }
            if (dot <= 0) {
                return "";
            }
            return name.substr(dot, name.len() - dot);
        }
        String::Str stem() {
            String::Str name = this->filename();
            if (name.isEmpty()) {
                return "";
            }
            int dot = name.len() - 1;
            while (dot >= 0 && name[dot] != '.') {
                dot--;
            }
            if (dot <= 0) {
                return name;
            }
            return name.substr(0, dot);
        }
        bool hasFilename() {
            return !(this->filename().isEmpty());
        }
        bool hasExtension() {
            return !(this->extension().isEmpty());
        }
        bool hasParent() {
            return this->parent().toString() != this->path;
        }
        Path normalize() {
            if (this->path.isEmpty()) {
                return Path(".");
            }
            bool absolute = this->isAbsolute();
            String::Str result = "";
            int i = 0;
            int length = this->path.len();
            while (i < length) {
                while (i < length && this->path[i] == '/') {
                    i++;
                }
                if (i >= length) {
                    break;
                }
                int start = i;
                while (i < length && this->path[i] != '/') {
                    i++;
                }
                String::Str component = this->path.substr(start, i - start);
                if (component == ".") {
                    component._destroy();
                    continue;
                }
                if (component == "..") {
                    if (result.len() > 0) {
                        int end = result.len() - 1;
                        while (end >= 0 && result[end] == '/') {
                            end--;
                        }
                        int begin = end;
                        while (begin >= 0 && result[begin] != '/') {
                            begin--;
                        }
                        String::Str previous = result.substr(begin + 1, end - begin);
                        bool isPrevDotDot = (previous == "..");
                        previous._destroy();

                        if (isPrevDotDot) {
                            if (!absolute) {
                                if (result.isEmpty()) {
                                    result = "..";
                                } else {
                                    result += "/..";
                                }
                            }
                        } else {
                            String::Str next = (begin < 0) ? String::Str("") : result.substr(0, begin);
                            result._destroy();
                            result = next;
                        }
                    } else {
                        if (!absolute) {
                            if (result.isEmpty()) {
                                result = "..";
                            } else {
                                result += "/..";
                            }
                        }
                    }
                    component._destroy();
                    continue;
                }
                if (!absolute && result.isEmpty()) {
                    result = component;
                } else {
                    if (result != "/") {
                        result += "/";
                    }
                    result += component;
                    component._destroy();
                }
            }
            if (result.isEmpty()) {
                if (absolute) {
                    return Path("/");
                } return Path(".");
            }
            return Path(result);
        }
        Path absolute() {
            if (this->isAbsolute()) {
                return this->normalize();
            }
            Path cwdPath = getCwd();
            if (this->path.isEmpty()) {
                Path res = cwdPath.normalize();
                cwdPath._destroy();
                return res;
            }
            Path joined = cwdPath / this->path;
            cwdPath._destroy();
            Path res = joined.normalize();
            joined._destroy();
            return res;
        }
        Path canonical() {
            Path absolutePath = this->absolute();
            char *str = realpath(absolutePath.c_str(), nullptr);
            absolutePath._destroy();
            if (!str) {
                panic "Cannot canonicalize nonexistent path";
            }
            addr_t len = 0;
            while (str[len] != '\0') {
                len++;
            }
            return Path(str, len);
        }
        bool exists() {
            FileStatus status = this->status();
            return status.exists;
        }
        addr_t fileSize() {
            FileStatus status = this->status();
            return status.size;
        }
        DateTime lastWriteTime() {
            FileStatus status = this->status();
            return status.modified;
        }
        DateTime lastAccessTime() {
            FileStatus status = this->status();
            return status.accessed;
        }
        DateTime creationTime() {
            FileStatus status = this->status();
            return status.created;
        }
        FileStatus status() {
            FileStatus status = FileStatus{};
            struct_stat st = struct_stat{};
            if (stat(this->c_str(), &st) != 0) {
                status.exists = false;
                status.filetype = FileType.Unknown;
                return status;
            }
            status.exists = true;
            i32u_t mode_type = st.st_mode & 0o170000iu;
            if (mode_type == 0o100000iu) {
                status.filetype = FileType.File;
            } else if (mode_type == 0o040000iu) {
                status.filetype = FileType.Directory;
            } else {
                status.filetype = FileType.Other;
            }
            status.size = (st.st_size as addr_t);
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
            status.accessed = (st.st_atimespec.tv_sec as addr_t);
            status.modified = (st.st_mtimespec.tv_sec as addr_t);
            status.created  = (st.st_birthtimespec.tv_sec as addr_t);
#else
            status.accessed = (st.st_atim.tv_sec as addr_t);
            status.modified = (st.st_mtim.tv_sec as addr_t);
            status.created  = (st.st_ctim.tv_sec as addr_t);
#endif
            status.permissions = ((st.st_mode & 0o7777iu) as short int);
            return status;
        }
        FileStatus linkStatus() {
            FileStatus status = FileStatus{};
            struct_stat st = struct_stat{};
            if (lstat(this->c_str(), &st) != 0) {
                status.exists = false;
                status.filetype = FileType.Unknown;
                return status;
            }
            status.exists = true;
            i32u_t mode_type = st.st_mode & 0o170000iu;
            if (mode_type == 0o100000iu) {
                status.filetype = FileType.File;
            } else if (mode_type == 0o040000iu) {
                status.filetype = FileType.Directory;
            } else if (mode_type == 0o120000iu) {
                status.filetype = FileType.Symlink;
            } else {
                status.filetype = FileType.Other;
            }
            status.size = (st.st_size as addr_t);
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
            status.accessed = (st.st_atimespec.tv_sec as addr_t);
            status.modified = (st.st_mtimespec.tv_sec as addr_t);
            status.created  = (st.st_birthtimespec.tv_sec as addr_t);
#else
            status.accessed = (st.st_atim.tv_sec as addr_t);
            status.modified = (st.st_mtim.tv_sec as addr_t);
            status.created  = (st.st_ctim.tv_sec as addr_t);
#endif
            status.permissions = ((st.st_mode & 0o7777iu) as short int);
            return status;
        }
        addr_t size() {
            return this->status().size;
        }
        bool isHidden() {
            String::Str name = this->filename();
            if (name.isEmpty() || name == "." || name == "..") {
                return false;
            }
            return name[0] == '.';
        }
        bool isFile() {
            return this->linkStatus().filetype == FileType.File;
        }
        bool isDirectory() {
            return this->linkStatus().filetype == FileType.Directory;
        }
        bool isSymlink() {
            return this->linkStatus().filetype == FileType.Symlink;
        }
        void _destroy() {
            this->path._destroy();
        }
    }
    Path getCwd() {
        char *str = getcwd(nullptr, 0);
        if (!str) {
            panic "Failed to get current working directory";
        }
        addr_t len = 0;
        while (str[len] != '\0') {
            len++;
        }
        return Path(str, len);
    }
    class InputStream {
        private int fd;
        private addr_t most_recent;
        InputStream() {
            this->fd = -1;
            this->most_recent = 0;
        }
        InputStream(Path path) {
            this->most_recent = 0;
            this->open(path);
        }
        void open(Path path) {
            if (path.isEmpty()) {
                panic "Cannot read a empty file";
            }
            if (this->isOpen()) {
                this->close();
            }
            Path absPath = path.absolute();
            this->fd = `open(absPath.c_str(), "r");
            absPath._destroy();
            if (this->fd < 0) {
                panic "Failed to open file for reading";
            }
        }
        // InputStream now owns fd.
        void setFd(int fd) {
            if (this->isOpen()) {
                this->close();
            }
            this->fd = fd;
        }
        char get() {
            char c;
            if (!this->isOpen()) panic "Cannot get a uninitialized InputStream";
            int bytesRead = `read(this->fd, &c, 1);
            if (bytesRead < 0) {
                panic "Failed to read from InputStream";
            }
            this->most_recent = (bytesRead as addr_t);
            if (bytesRead != 1) return '\0';
            return c;
        }
        char* getline(char till = '\n') {
            if (!this->isOpen()) {
                panic "Cannot get a uninitializd InputStream";
            }
            addr_t capacity = 64;
            addr_t byteReadCount = 0;
            char *buf = `malloc(capacity);
            if (!buf) panic "Out of memory";
            while (true) {
                char c = '\0';
                int read = `read(this->fd, &c, 1);
                if (read < 0) {
                    `free(buf);
                    panic "Failed to read from InputStream";
                }
                if (read != 1 || c == till) {
                    break;
                }
                if (byteReadCount + 1 >= capacity) {
                    capacity *= 2;
                    char *new_buf = `realloc(buf, capacity);
                    if (!new_buf) {
                        `free(buf);
                        panic "Out of memory";
                    }
                    buf = new_buf;
                }
                buf[byteReadCount] = c;
                byteReadCount++;
            }
            buf[byteReadCount] = '\0';
            this->most_recent = byteReadCount;
            return buf;
        }
        void read(char *dest, addr_t count) {
            if (!this->isOpen()) {
                panic "Cannot read from an uninitialized InputStream";
            }
            long int bytesRead = `read(this->fd, dest, count);
            if (bytesRead < 0) {
                panic "Failed to read from InputStream";
            }
            this->most_recent = (bytesRead as addr_t);
        }
        addr_t gcount() {
            return this->most_recent;
        }
        bool isOpen() {
            return this->fd != -1;
        }
        void close() {
            if (this->isOpen()) {
                `close(this->fd);
                this->fd = -1;
            }
        }
        void _destroy() {
            this->close();
        }
    }
    class OutputStream {
        private int fd;
        OutputStream() {
            this->fd = -1;
        }
        OutputStream(char *cpath) {
            this->fd = -1;
            Path path = Path(cpath);
            this->open(path);
            path._destroy();
        }
        OutputStream(Path path) {
            this->fd = -1;
            this->open(path);
        }
        void open(Path path, bool append = false) {
            if (this->isOpen()) {
                this->close();
            }
            Path absolutePath = path.absolute(); 
            if (append) {
                this->fd = `open(absolutePath.c_str(), "a");
            } else {
                this->fd = `open(absolutePath.c_str(), "w");
            }
            absolutePath._destroy();
            if (this->fd < 0) {
                panic "Cannot open file for writing";
            }
        }
        // OutputStream now owns fd
        void setFd(int fd) {
            if (this->isOpen()) {
                this->close();
            }
            this->fd = fd;
        }
        void put(char c) {
            if (!this->isOpen()) {
                panic "Cannot put to an uninitialized OutputStream";
            }
            `write(this->fd, &c);
        }
        void write(char *data) {
            if (!this->isOpen()) {
                panic "Cannot write to an uninitialized OutputStream";
            }
            `write(this->fd, data);
        }
        void write(String::Str data) {
            if (!this->isOpen()) {
                panic "Cannot write to an uninitialized OutputStream";
            }
            `write(this->fd, data.c_str(), data.len());
        }
        void write(char *data, addr_t count) {
            if (!this->isOpen()) {
                panic "Cannot write to an uninitialized OutputStream";
            }
            `write(this->fd, data, count);
        }
        bool isOpen() {
            return this->fd != -1;
        }
        void close() {
            if (!this->isOpen()) {
                return;
            }
            `close(this->fd);
            this->fd = -1;
        }
        void _destroy() {
            this->close();
        }
    }
    class RWStream {
        private int fd;
        private addr_t most_recent_read;
        RWStream() {
            this->fd = -1;
            this->most_recent_read = 0;
        }
        RWStream(Path path) {
            this->fd = -1;
            this->most_recent_read = 0;
            this->open(path);
        }
        void open(Path path) {
            if (path.isEmpty()) {
                panic "Cannot read/write to an empty file";
            }
            if (this->isOpen()) {
                this->close();
            }
            Path absPath = path.absolute();
            this->fd = `open(absPath.c_str(), "r+");
            absPath._destroy();
            if (this->fd == -1) {
                panic "Cannot open file for reading/writing";
            }
        }
        // RWStream now owns
        void setFd(int fd) {
            if (this->isOpen()) {
                this->close();
            }
            this->fd = fd;
            this->most_recent_read = 0;
        }
        void put(char c) {
            if (!this->isOpen()) {
                panic "Cannot put to an uninitialized RWStream";
            }
            `write(this->fd, &c);
        }
        void write(char *data) {
            if (!this->isOpen()) {
                panic "Cannot write to an uninitialized RWStream";
            }
            `write(this->fd, data);
        }
        char get() {
            char c;
            if (!this->isOpen()) panic "Cannot get a uninitialized RWStream";
            int bytesRead = `read(this->fd, &c, 1);
            if (bytesRead < 0) {
                panic "Failed to read from RWStream";
            }
            this->most_recent_read = (bytesRead as addr_t);
            if (bytesRead != 1) return '\0';
            return c;
        }
        char* getline(char till = '\n') {
            if (!this->isOpen()) {
                panic "Cannot get a uninitializd RWStream";
            }
            addr_t capacity = 64;
            addr_t byteReadCount = 0;
            char *buf = `malloc(capacity);
            if (!buf) panic "Out of memory";
            while (true) {
                char c = '\0';
                int read = `read(this->fd, &c, 1);
                if (read < 0) {
                    `free(buf);
                    panic "Failed to read from RWStream";
                }
                if (read != 1 || c == till) {
                    break;
                }
                if (byteReadCount + 1 >= capacity) {
                    capacity *= 2;
                    char *new_buf = `realloc(buf, capacity);
                    if (!new_buf) {
                        `free(buf);
                        panic "Out of memory";
                    }
                    buf = new_buf;
                }
                buf[byteReadCount] = c;
                byteReadCount++;
            }
            buf[byteReadCount] = '\0';
            this->most_recent_read = byteReadCount;
            return buf;
        }
        void read(char *dest, addr_t count) {
            if (!this->isOpen()) {
                panic "Cannot read from an uninitialized RWStream";
            }
            long int bytesRead = `read(this->fd, dest, count);
            if (bytesRead < 0) {
                panic "Failed to read from RWStream";
            }
            this->most_recent_read = (bytesRead as addr_t);
        }
        addr_t gcount() {
            return this->most_recent_read;
        }
        bool isOpen() {
            return this->fd != -1;
        }
        void close() {
            if (!this->isOpen()) {
                return;
            }
            `close(this->fd);
            this->fd = -1;
            this->most_recent_read = 0;
        }
        void _destroy() {
            this->close();
        }
    }
    class DirectoryIterator {
        private void* dir;
        private Path directory;
        private String::Str next_name;
        private bool cached;
        private bool finished;
        DirectoryIterator() {
            this->dir = nullptr;
            this->cached = false;
            this->finished = true;
        }
        DirectoryIterator(Path path) {
            this->dir = nullptr;
            this->directory = path;
            this->next_name = "";
            this->cached = false;
            this->finished = false;
            if (path.isEmpty()) {
                panic "Cannot iterate an empty directory";
            }
            if (!path.isDirectory()) {
                panic "Cannot iterate a non-directory";
            }
            Path absPath = path.absolute();
            this->dir = opendir(absPath.c_str());
            absPath._destroy();
            if (!this->dir) {
                panic "Cannot open directory";
            }
        }
        private bool __readNext() {
            if (this->cached) {
                return true;
            }
            if (this->finished) {
                return false;
            }
            while (true) {
                dirent *entry = readdir(this->dir);
                if (!entry) {
                    this->finished = true;
                    return false;
                }
                String::Str name = entry->d_name;
                if (name == "." || name == "..") {
                    continue;
                }
                this->next_name = name;
                this->cached = true;
                return true;
            }
        }
        bool hasNext() {
            return this->__readNext();
        }
        Path next() {
            if (!this->__readNext()) {
                panic "DirectoryIterator has no next entry";
            }
            Path result = this->directory / this->next_name;
            this->cached = false;
            this->next_name = "";
            return result;
        }
        void close() {
            if (this->dir == nullptr) {
                return;
            }
            closedir(this->dir);
            this->dir = nullptr;
            this->cached = false;
            this->finished = true;
            this->next_name = "";
        }
        bool isOpen() {
            return this->dir != nullptr;
        }
        void _destroy() {
            this->close();
        }
    }
    bool createDirectory(Path path, int mode = 0o755) {
        if (path.isEmpty()) {
            panic "Cannot create an empty directory";
        }
        if (path.exists()) {
            return false;
        }
        Path absPath = path.absolute();
        defer absPath._destroy();
        if (mkdir(absPath.c_str(), mode) < 0) {
            panic "Failed to create directory";
        }
        return true;
    }
    bool createDirectories(Path path) {
        if (path.isEmpty()) {
            panic "Cannot create an empty directory";
        }
        if (path.exists()) {
            if (!path.isDirectory()) {
                panic "Path exists and is not a directory";
            }
            return false;
        }
        Path parent = path.parent();
        if (!parent.isEmpty() && !parent.exists()) {
            createDirectories(parent);
        }
        return createDirectory(path);
    }
    bool remove(Path path) {
        if (path.isEmpty()) {
            panic "Cannot remove an empty path";
        }
        FileStatus st = path.linkStatus();
        if (!st.exists) {
            return false;
        }
        char *cpath = path.absolute().c_str();
        int res = (st.filetype == FileType.Directory) ? rmdir(cpath) : unlink(cpath);
        `free(cpath);
        if (res != 0) {
            panic "Failed to remove path";
        }
        return true;
    }
    bool removeAll(Path path) {
        if (path.isEmpty()) {
            panic "Cannot remove an empty path";
        }
        if (!path.exists()) {
            return false;
        }
        if (path.isDirectory() && !path.isSymlink()) {
            DirectoryIterator iterator = DirectoryIterator(path);
            while (iterator.hasNext()) {
                removeAll(iterator.next());
            }
            iterator.close();
        }
        remove(path);
        return true;
    }
    bool move(Path from, Path to) {
        if (from.isEmpty() || to.isEmpty()) {
            panic "Cannot rename using an empty path";
        }
        Path absFrom = from.absolute();
        Path absTo = to.absolute();
        defer {
            absFrom._destroy();
            absTo._destroy();
        }
        if (rename(absFrom.c_str(), absTo.c_str()) < 0) {
            panic "Failed to rename path";
        }
        return true;
    }
    void copy(Path source, Path destination) {
        if (source.isEmpty() || destination.isEmpty()) {
            panic "Cannot copy using an empty path";
        }
        if (!source.exists()) {
            panic "Source does not exist";
        }
        if (source.isDirectory() && !source.isSymlink()) {
            if (destination.exists()) {
                if (!destination.isDirectory()) {
                    panic "Destination exists and is not a directory";
                }
            } else {
                createDirectory(destination);
            }
            DirectoryIterator iterator = DirectoryIterator(source);
            while (iterator.hasNext()) {
                Path child = iterator.next();
                Path target = destination / child.filename();
                copy(child, target);
            }
            iterator.close();
            return;
        }
        InputStream input = InputStream(source);
        OutputStream output = OutputStream(destination);
        char *buffer = `malloc(8192a);
        if (!buffer) {
            input.close();
            output.close();
            panic "Out of memory";
        }
        while (true) {
            input.read(buffer, 8192a);
            addr_t count = input.gcount();
            if (count == 0) {
                break;
            }
            output.write(buffer, count);
        }
        `free(buffer);
        input.close();
        output.close();
    }
}
