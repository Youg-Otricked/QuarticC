//!===----------------------------------------------------------------------===!//
//!
//! Part of the QuarticC programming language standard library, MIT license.
//!
//!===----------------------------------------------------------------------===!//
//!

//! BEGIN_DEP Filesystem
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <stdio.h>
//! END_DEP

namespace Exported {
}
namespace CoreConcepts {
    concept Eq {
        1_of {
            bool operator==(Self other);
            bool operator==(Self self, Self other);
        }
    }
    concept Allocated {
        at_least 1_of {
            void _destroy();
            void _destroy(Self self);
        }
    }
}
namespace Errors {
    enum Codes { OK; Unknown; NotFound; InvalidArgument; OutOfBounds; Unsupported; }
    type Error<T> = T|Codes;
}
namespace Math {
    double e() {
        return 2.71828182845904523536;
    }
    
    double pi() {
        return 3.14159265358979323846;
    }
    type Floating = float | double;
    int ceil(Floating a) {
        double d;
        if (typeof a == double) d = (a as double);
        else d = `to_double(a as float);
        int i = `to_int(d);
        if (d == `to_double(i)) {
            return i;
        } else if (d > 0) {
            return i + 1;
        } else {
            return i;
        }
    }
    int floor(Floating a) {
        double d;
        if (typeof a == double) d = (a as double);
        else d = `to_double(a as float);
        int i = `to_int(d);
        if (d >= 0) {
            return i;
        } else {
            if (d == `to_double(i)) {
                return i;
            } else {
                return i - 1;
            }
        }
    }
    double sin(double x) {
        double pi = 3.14159265358979323846;
        while (x > pi) { x -= 2 * pi; }
        while (x < -pi) { x += 2 * pi; }
        
        double result = 0.0;
        double term = x;
        int n = 1;
        for (int i = 0; i < 10; i++) {
            result += term;
            term *= -1.0 * x * x / ((2 * n) * (2 * n + 1));
            n++;
        }
        
        return result;
    }
    double cos(double x) {
        
        double pi = 3.14159265358979323846;
        while (x > pi) { x -= 2 * pi; }
        while (x < -pi) { x += 2 * pi; }
        
        double result = 0.0;
        double term = 1.0;
        int n = 1;
        
        for (int i = 0; i < 10; i++) {
            result += term;
            term *= -1.0 * x * x / ((2 * n - 1) * (2 * n));
            n++;
        }
        
        return result;
    }
    double tan(double x) {
        return `ternary(sin(x) == 0.0 || cos(x) == 0.0, 0.0, sin(x) / cos(x));
    }
    Errors::Error<double> log(double x) {
        if (x <= 0) {
            return Errors::Codes.InvalidArgument;
        }
        double log2 = 0.693147180559945309417;
        int n = 0;
        
        while (x > 2.0) {
            x /= 2.0;
            n++;
        }
        while (x < 0.5) {
            x *= 2.0;
            n--;
        }
        double y = x - 1.0;
        double result = 0.0;
        double term = y;
        
        for (int i = 1; i <= 20; i++) {
            result += term / `to_double(i);
            term *= -y;
        }
        
        return result + n * log2;
    }
}
namespace String {
    struct View {
        char *data;
        addr_t length;
    }
    class Str {
        static addr_t NOT_FOUND = ~(0a);
        private char *data;    
        private addr_t length;
        private addr_t capacity;
        Str(char *data) {
            addr_t length = 0;
            while (data[length] != '\0') {
                length++;
            }
            this->length = length;
            char* heap_str = `malloc(length + 1);
            `memcpy(heap_str, data, length + 1);
            this->data = heap_str;
            this->capacity = length + 1;
        }
        Str(addr_t copies, char letter) {
            this->length = copies;
            char* heap_str = `malloc(copies + 1);
            for (addr_t i = 0; i < copies; i++) {
                heap_str[i] = letter;
            }
            heap_str[copies] = '\0';
            this->data = heap_str;
            this->capacity = copies + 1;
            this->capacity = copies + 1;
        }
        Str(char *data, addr_t length) {
            this->data = data;
            this->capacity = length + 1;
            this->length = length;
        }
        Str operator=(char* data) {
            `free(this->data);
            this->data = nullptr;
            addr_t length = 0;
            while (data[length] != '\0') {
                length++;
            }
            this->length = length;
            char* heap_str = `malloc(length + 1);
            `memcpy(heap_str, data, length + 1);
            this->data = heap_str;
            this->capacity = length + 1;
            return *this;
        }
        addr_t len() {
            return this->length;
        }
        Str substr(addr_t start, addr_t length) {
            if (length < 0) {
                panic "attempted to extract a negative length subtring";
            }
            if (start > this->length || length > this->length - start) {
                panic "attempted to extract a substring larger than the length of a string";
            }
            char *alloc = `malloc((sizeof char) * (length + 1));
            for (addr_t i = 0a; i < length; i++) {
                alloc[i] = this->data[i + start];
            }
            alloc[length] = '\0';
            Str result = Str(alloc, length);
            return result;
        }
        View subView(addr_t start, addr_t length) {
            if (start > this->length || length > this->length - start) {
                panic "substring view out of bounds";
            }
            return View {
                data: this->data + start,
                length: length
            };
        }
        addr_t find(Str other, addr_t offset = 0) {
            if (offset > this->length) {
                return Str::NOT_FOUND;
            }
            if (other.length == 0) {
                return offset;
            }
            if (other.length > this->length - offset) {
                return Str::NOT_FOUND;
            }
            for (addr_t i = offset; i <= this->length - other.length; i++) {
                bool has_match = true;
                for (addr_t j = 0; j < other.length; j++) {
                    if (this->data[i + j] != other.data[j]) {
                        has_match = false;
                        break;
                    }
                }
                if (has_match) {
                    return i;
                }
            }
            return Str::NOT_FOUND;
        }
        bool contains(Str other) {
            return this->find(other) != Str::NOT_FOUND;
        }
        bool startsWith(Str other) {
            return this->find(other) == 0a;
        }
        bool endsWith(Str other) {
            if (other.length > this->length) return false;
            return this->find(other, this->length - other.length) == this->length - other.length;
        }
        bool isEmpty() {
            return this->length == 0a;
        }
        private bool eq(Str other) {
            if (this->length != other.length) return false;
            for (addr_t i = 0; i < this->length; i++) {
                if (this->data[i] != other.data[i]) return false;
            }
            return true;
        }
        bool operator==(Str other) {
            return this->eq(other);
        }
        bool operator!=(Str other) {
            return !this->eq(other);
        }
        bool _eval() {
            return !this->isEmpty();
        }
        Str operator+(char *other) {
            addr_t length = 0;
            while (other[length] != '\0') {
                length++;
            }
            char *data_2 = `malloc((sizeof char) * (this->length + length + 1));
            for (addr_t i = 0; i < this->length; i++) {
                data_2[i] = this->data[i];
            }
            for (addr_t i = 0; i < length; i++) {
                data_2[i + this->length] = other[i];
            }
            data_2[this->length + length] = '\0';
            return Str(data_2, this->length + length);
        }
        Str operator+=(char *other) {
            addr_t length = 0;
            while (other[length] != '\0') {
                length++;
            }
            addr_t new_length = this->length + length;
            this->data = `realloc(
                this->data,
                (sizeof char) * (new_length + 1)
            );
            for (addr_t i = 0; i < length; i++) {
                this->data[this->length + i] = other[i];
            }
            this->length = new_length;
            this->capacity = new_length + 1;
            this->data[this->length] = '\0';
            return *this;
        }
        Str operator+(Str other) {
            char *data_2 = `malloc((sizeof char) * (this->length + other.length + 1));
            for (addr_t i = 0; i < this->length; i++) {
                data_2[i] = this->data[i];
            }
            for (addr_t i = 0; i < other.length; i++) {
                data_2[i + this->length] = other.data[i];
            }
            data_2[this->length + other.length] = '\0';
            return Str(data_2, this->length + other.length);
        }
        Str operator+=(Str other) {
            addr_t new_length = this->length + other.length;
            this->data = `realloc(
                this->data,
                (sizeof char) * (new_length + 1)
            );
            for (addr_t i = 0; i < other.length; i++) {
                this->data[this->length + i] = other.data[i];
            }
            this->length = new_length;
            this->capacity = new_length + 1;
            this->data[this->length] = '\0';
            return *this;
        }
        char& operator[](addr_t index) {
            if (index >= this->length) {
                panic "string index out of bounds";
            }
            return this->data[index];
        }
        void _destroy() {
            `free(this->data);
            this->data = nullptr;
        }
        void insert(addr_t index, Str str) {
            if (index > this->length) {
                panic "string insertion index out of bounds";
            }
            addr_t new_length = this->length + str.length;
            if (new_length + 1 > this->capacity) {
                this->capacity = new_length + 1;
                this->data = `realloc(this->data, (sizeof char) * this->capacity);
            }
            for (addr_t i = this->length; i > index; i--) {
                this->data[i + str.length - 1] = this->data[i - 1];
            }
            for (addr_t i = 0; i < str.length; i++) {
                this->data[index + i] = str.data[i];
            }
            this->length = new_length;
            this->data[this->length] = '\0';
        }
        void erase(addr_t start, addr_t length) {
            if (start > this->length || length > this->length - start) {
                panic "string erase range out of bounds";
            }
            if (length == 0) {
                return;
            }
            for (addr_t i = start; i < this->length - length; i++) {
                this->data[i] = this->data[i + length];
            }
            this->length -= length;
            this->data[this->length] = '\0';
        } 
        private bool streq(char *data) {
            addr_t i = 0;
            while (this->data[i] != '\0' && data[i] != '\0') {
                if (this->data[i] != data[i]) {
                    return false;
                }
                i++;
            }
            return this->data[i] == data[i];
        }
        bool operator==(char *data) {
            return this->streq(data);
        }
        bool operator!=(char *data) {
            return !this->streq(data);
        }
        bool toBool() {
            return this->streq("true") ? true : false;
        }
        qbool toQBool() {
            return this->streq("qtrue") ? qtrue : this->streq("both") ? both : this->streq("qfalse") ? qfalse : none;
        }
        char *c_str() {
            return this->data;   
        }
    }
    Str proves CoreConcepts::Allocated;
}
namespace IO {
    int output = 1;
    enum IntegerFmt {
        DECIMAL;
        OCTAL;
        HEX;
        BINARY;
    }
    void printInteger(long int value, IntegerFmt fmt, nibble width, bool zero_pad) {
        char[68] buffer = [char, 68];
        byte offset = 0y;
        if (fmt != IntegerFmt.DECIMAL) {
            offset = 2y;
            buffer[0] = '0';
            match (fmt) {
                IntegerFmt.DECIMAL => unreachable;
                IntegerFmt.OCTAL => buffer[1] = 'o';
                IntegerFmt.HEX => buffer[1] = 'x';
                IntegerFmt.BINARY => buffer[1] = 'b';
            }
        }
        if (value == 0l) {
            if (width > 0n) {
                for (nibble i = 0n; i < width - 1; i++) {
                    buffer[i + offset] = fmt == IntegerFmt.DECIMAL ? zero_pad ? '0' : ' ' : '0';
                }
                buffer[width - 1 + offset] = '0';
                buffer[offset + width] = '\0';
                `write(output, &(buffer[0]));
                return;
            } else {
                buffer[offset] = '0';
                buffer[offset + 1] = '\0';
                `write(output, &(buffer[0]));
                return;
            }
        } else {
            bool negative = value < 0l && fmt == IntegerFmt.DECIMAL;
            char[64] digits = [char, 64];
            int count = 0;
            match (fmt) {
                IntegerFmt.DECIMAL => {
                    long int v = value;
                    while (v != 0l) {
                        long int d = v % 10l;
                        if (d < 0l) { d = -d; }
                        digits[count] = ('0' + d) as char;
                        count++;
                        v = v / 10l;
                    }
                }
                IntegerFmt.OCTAL => {
                    for (int shift = 0; shift < 64; shift += 3) {
                        long int d = (value |> shift) & 7l;
                        digits[count] = ('0' + d) as char;
                        count++;
                    }
                }
                IntegerFmt.HEX => {
                    for (int shift = 0; shift < 64; shift += 4) {
                        long int d = (value |> shift) & 15l;
                        digits[count] = (d < 10l ? '0' + d : 'a' + (d - 10l)) as char;
                        count++;
                    }
                }
                IntegerFmt.BINARY => {
                    for (int shift = 0; shift < 64; shift++) {
                        long int d = (value |> shift) & 1l;
                        digits[count] = ('0' + d) as char;
                        count++;
                    }
                }
            }
            while (count > 1 && digits[count - 1] == '0') {
                count--;
            }
            int pos = fmt == IntegerFmt.DECIMAL ? 0 : 2;
            int field_len = count + (negative ? 1 : 0);
            int pad = width > field_len ? width - field_len : 0;
            if (fmt == IntegerFmt.DECIMAL && !zero_pad) {
                for (int i = 0; i < pad; i++) { buffer[pos] = ' '; pos++; }
                if (negative) { buffer[pos] = '-'; pos++; }
            } else {
                if (negative) { buffer[pos] = '-'; pos++; }
                for (int i = 0; i < pad; i++) { buffer[pos] = '0'; pos++; }
            }
            for (int i = count - 1; i >= 0; i--) {
                buffer[pos] = digits[i];
                pos++;
            }
            buffer[pos] = '\0';
            `write(output, &(buffer[0]));
        }
    }
    void printUnsignedInteger(addr_t value, IntegerFmt fmt, nibble width, bool zero_pad) {
        char[68] buffer = [char, 68];
        byte offset = 0y;
        if (fmt != IntegerFmt.DECIMAL) {
            offset = 2y;
            buffer[0] = '0';
            match (fmt) {
                IntegerFmt.DECIMAL => unreachable;
                IntegerFmt.OCTAL => buffer[1] = 'o';
                IntegerFmt.HEX => buffer[1] = 'x';
                IntegerFmt.BINARY => buffer[1] = 'b';
            }
        }
        if (value == 0a) {
            if (width > 0n) {
                for (nibble i = 0n; i < width - 1; i++) {
                    buffer[i + offset] = fmt == IntegerFmt.DECIMAL ? zero_pad ? '0' : ' ' : '0';
                }
                buffer[width - 1 + offset] = '0';
                buffer[offset + width] = '\0';
                `write(output, &(buffer[0]));
                return;
            } else {
                buffer[offset] = '0';
                buffer[offset + 1] = '\0';
                `write(output, &(buffer[0]));
                return;
            }
        } else {
            char[64] digits = [char, 64];
            int count = 0;
            match (fmt) {
                IntegerFmt.DECIMAL => {
                    addr_t v = value;
                    while (v != 0a) {
                        addr_t d = v % 10l;
                        digits[count] = ('0' + d) as char;
                        count++;
                        v = v / 10l;
                    }
                }
                IntegerFmt.OCTAL => {
                    for (int shift = 0; shift < 64; shift += 3) {
                        addr_t d = (value |> shift) & 7l;
                        digits[count] = ('0' + d) as char;
                        count++;
                    }
                }
                IntegerFmt.HEX => {
                    for (int shift = 0; shift < 64; shift += 4) {
                        addr_t d = (value |> shift) & 15l;
                        digits[count] = (d < 10l ? '0' + d : 'a' + (d - 10l)) as char;
                        count++;
                    }
                }
                IntegerFmt.BINARY => {
                    for (int shift = 0; shift < 64; shift++) {
                        addr_t d = (value |> shift) & 1l;
                        digits[count] = ('0' + d) as char;
                        count++;
                    }
                }
            }
            while (count > 1 && digits[count - 1] == '0') {
                count--;
            }
            int pos = fmt == IntegerFmt.DECIMAL ? 0 : 2;
            int pad = width > count ? width - count : 0;
            if (fmt == IntegerFmt.DECIMAL && !zero_pad) {
                for (int i = 0; i < pad; i++) { buffer[pos] = ' '; pos++; }
            } else {
                for (int i = 0; i < pad; i++) { buffer[pos] = '0'; pos++; }
            }
            for (int i = count - 1; i >= 0; i--) {
                buffer[pos] = digits[i];
                pos++;
            }
            buffer[pos] = '\0';
            `write(output, &(buffer[0]));
        }
    }
    void printDecimal(double value, nibble width, nibble precision, bool zero_pad) {
        char[64] buffer = [char, 64];
        char[32] digits = [char, 32];
        bool negative = value < 0.0;
        if (negative) { value = -value; }
        long int int_part = `to_long_int(value);
        double frac = value - `to_double(int_part);
        long int scale = 1l;
        for (int i = 0; i < precision; i++) { scale *= 10l; }
        long int frac_scaled = (frac * scale + 0.5) as long int;
        if (frac_scaled >= scale) {
            int_part = int_part + 1l;
            frac_scaled = frac_scaled - scale;
        }
        if (int_part == 0l && frac_scaled == 0l) { negative = false; }
        int int_count = 0;
        if (int_part == 0l) {
            digits[0] = '0';
            int_count = 1;
        } else {
            long int v = int_part;
            while (v != 0l) {
                digits[int_count] = ('0' + (v % 10l)) as char;
                int_count++;
                v /= 10l;
            }
        }
        char[16] frac_digits = [char, 16];
        long int f = frac_scaled;
        for (int i = precision - 1; i >= 0; i--) {
            frac_digits[i] = ('0' + (f % 10l)) as char;
            f /= 10l;
        }
        int field_len = int_count + (negative ? 1 : 0) + (precision > 0 ? 1 + precision : 0);
        int pad = width > field_len ? width - field_len : 0;
        int pos = 0;
        if (!zero_pad) {
            for (int i = 0; i < pad; i++) { buffer[pos] = ' '; pos++; }
            if (negative) { buffer[pos] = '-'; pos++; }
        } else {
            if (negative) { buffer[pos] = '-'; pos++; }
            for (int i = 0; i < pad; i++) { buffer[pos] = '0'; pos++; }
        }
        for (int i = int_count - 1; i >= 0; i--) {
            buffer[pos] = digits[i];
            pos++;
        }
        if (precision > 0) {
            buffer[pos] = '.';
            pos++;
            for (int i = 0; i < precision; i++) {
                buffer[pos] = frac_digits[i];
                pos++;
            }
        }
        buffer[pos] = '\0';
        `write(output, &(buffer[0]));
    }
    void printChar(char value) {
        char[2] v = [value, '\0'];
        `write(output, &(v[0])); 
    }
    void printBool(bool value) {
        `write(output, value ? "true" : "false"); 
    }
    void printQbool(qbool value) {
        `write(output, value == qtrue ? "qtrue" : value == qfalse ? "qfalse" : value == both ? "both" : "none"); 
    }
    void printString(char *value) {
        `write(output, value); 
    }
    void qout(char *fmt_string, ...args) {
        addr_t length = 0a;
        while (fmt_string[length] != '\0') {
            length++;
        }
        addr_t i = 0a;
        while (i < length) {
            char c = fmt_string[i];
            if (c != '%') {
                printChar(c);
                i++;
            } else {
                i++;
                if (i >= length) {
                    printChar('%');
                } else {
                    bool zero_pad = false;
                    if (fmt_string[i] == '0') {
                        zero_pad = true;
                        i++;
                    }
                    int width_i = 0;
                    while (i < length && fmt_string[i] >= '0' && fmt_string[i] <= '9') {
                        width_i = width_i * 10 + (fmt_string[i] - '0');
                        i++;
                    }
                    if (width_i > 15) { width_i = 15; }
                    nibble width = width_i as nibble;
                    int prec_i = 6;
                    if (i < length && fmt_string[i] == '.') {
                        i++;
                        prec_i = 0;
                        while (i < length && fmt_string[i] >= '0' && fmt_string[i] <= '9') {
                            prec_i = prec_i * 10 + (fmt_string[i] - '0');
                            i++;
                        }
                        if (prec_i > 15) { prec_i = 15; }
                    }
                    nibble precision = prec_i as nibble;
                    if (i >= length) {
                        printChar('%');
                    } else {
                        char spec = fmt_string[i];
                        i++;
                        if (spec == '%') {
                            printChar('%');
                        } else if (`is_empty(args)) {
                            printChar('%');
                            printChar(spec);
                        } else if (spec == 'd' || spec == 'i') {
                            printInteger(`next(args, long int), IntegerFmt.DECIMAL, width, zero_pad);
                        } else if (spec == 'p') {
                            printUnsignedInteger(`to_address(`next(args, void*)), IntegerFmt.HEX, width, zero_pad);
                        } else if (spec == 'u') {
                            printUnsignedInteger(`next(args, addr_t), IntegerFmt.DECIMAL, width, zero_pad);
                        } else if (spec == 'x') {
                            printInteger(`next(args, long int), IntegerFmt.HEX, width, zero_pad);
                        } else if (spec == 'o') {
                            printInteger(`next(args, long int), IntegerFmt.OCTAL, width, zero_pad);
                        } else if (spec == 'b') {
                            printInteger(`next(args, long int), IntegerFmt.BINARY, width, zero_pad);
                        } else if (spec == 'f') {
                            printDecimal(`next(args, double), width, precision, zero_pad);
                        } else if (spec == 'c') {
                            printChar(`next(args, char));
                        } else if (spec == 's') {
                            printString(`next(args, char *));
                        } else if (spec == 't') {
                            printBool(`next(args, bool));
                        } else if (spec == 'q') {
                            printQbool(`next(args, qbool));
                        } else {
                            printChar('%');
                            printChar(spec);
                        }
                    }
                }
            }
        }
    }
    char *readUntil(char delim, bool stopAtNewline) {
        addr_t cap = 16;
        addr_t len = 0;
        char *res = `malloc((sizeof char) * (cap + 1));
        while (true) {
            char c;
            addr_t n = `read(0, &c, 1);
            if (n != 1) break;
            if (c == delim) break;
            if (stopAtNewline && c == '\n') break;
            if (len == cap) {
                cap = cap * 2;
                res = `realloc(res, (sizeof char) * (cap + 1));
            }
            res[len] = c;
            len = len + 1;
        }
        res[len] = 0;
        res = `realloc(res, (sizeof char) * (len + 1));
        return res;
    }
    char *getWord() {
        return readUntil(' ', true);
    }
    char *getLine() {
        return readUntil('\n', false);
    }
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
        Path operator/=(String::Str other) {
            if (this->path.isEmpty()) {
                this->path = other;
                return *this;
            }
            if (other.isEmpty()) {
                return *this;
            }
            if (this->path[this->path.len() - 1] == '/') {
                if (other[0] == '/') {
                    this->path += other.substr(1, other.len() - 1);
                } else {
                    this->path += other;
                }
                return *this;
            }
            if (other[0] == '/') {
                this->path += other;
                return *this;
            }
            this->path += "/";
            this->path += other;
            return *this;
        }
        Path operator/=(Path other) {
            (*this) /= other.path;
            return *this;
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
            String::Str filename = this->filename();
            defer filename._destroy();
            return !(filename.isEmpty());
        }
        bool hasExtension() {
            String::Str extension = this->extension();
            defer extension._destroy();
            return !(extension.isEmpty());
        }
        bool hasParent() {
            String::Str name = this->parent().toString();
            defer name._destroy();
            return name != this->path;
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
            defer name._destroy();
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
        InputStream(char *cpath) {
            this->fd = -1;
            this->most_recent = 0;
            Path path = Path(cpath);
            this->open(path);
            path._destroy();
        }
        InputStream(Path path) {
            this->fd = -1;
            this->most_recent = 0;
            this->open(path);
        }
        bool open(Path path) {
            if (path.isEmpty()) {
                return false;
            }
            if (this->isOpen()) {
                this->close();
            }
            Path absPath = path.absolute();
            this->fd = `open(absPath.c_str(), "r");
            absPath._destroy();
            if (this->fd < 0) {
                return false;
            }
            return true;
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
        bool open(Path path, bool append = false) {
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
                return false;
            }
            return true;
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
        RWStream(char *cpath) {
            this->fd = -1;
            this->most_recent_read = 0;
            Path path = Path(cpath);
            this->open(path);
            path._destroy();
        }
        RWStream(Path path) {
            this->fd = -1;
            this->most_recent_read = 0;
            this->open(path);
        }
        bool open(Path path) {
            if (path.isEmpty()) {
                return false;
            }
            if (this->isOpen()) {
                this->close();
            }
            Path absPath = path.absolute();
            this->fd = `open(absPath.c_str(), "r+");
            absPath._destroy();
            if (this->fd == -1) {
                return false;
            }
            return true;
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
        bool opened;
        DirectoryIterator() {
            this->dir = nullptr;
            this->cached = false;
            this->finished = true;
            this->opened = false;
        }
        DirectoryIterator(Path path) {
            this->dir = nullptr;
            this->directory = path;
            this->next_name = "";
            this->cached = false;
            this->finished = false;
            if (path.isEmpty()) {
                this->opened = false;
            } else {
                Path absPath = path.absolute();
                this->dir = opendir(absPath.c_str());
                absPath._destroy();
                if (!this->dir) {
                    this->opened = false;
                } else {
                    this->opened = true;
                }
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
            return false;
        }
        if (path.exists()) {
            return false;
        }
        Path absPath = path.absolute();
        defer absPath._destroy();
        if (mkdir(absPath.c_str(), mode) < 0) {
            return false;
        }
        return true;
    }
    bool createDirectories(Path path) {
        if (path.isEmpty()) {
            return false;
        }
        if (path.exists()) {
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
            return false;
        }
        FileStatus st = path.linkStatus();
        if (!st.exists) {
            return false;
        }
        char *cpath = path.absolute().c_str();
        int res = (st.filetype == FileType.Directory) ? rmdir(cpath) : unlink(cpath);
        `free(cpath);
        if (res != 0) {
            return false;
        }
        return true;
    }
    bool removeAll(Path path) {
        if (path.isEmpty()) {
            return false;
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
            return false;
        }
        Path absFrom = from.absolute();
        Path absTo = to.absolute();
        defer {
            absFrom._destroy();
            absTo._destroy();
        }
        if (rename(absFrom.c_str(), absTo.c_str()) < 0) {
            return false;
        }
        return true;
    }
    bool copy(Path source, Path destination) {
        if (source.isEmpty() || destination.isEmpty()) {
            return false;
        }
        if (!source.exists()) {
            return false;
        }
        if (source.isDirectory() && !source.isSymlink()) {
            if (destination.exists()) {
                if (!destination.isDirectory()) {
                    return false;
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
            return true;
        }
        InputStream input = InputStream(source);
        OutputStream output = OutputStream(destination);
        char *buffer = `malloc(8192a);
        if (!buffer) {
            input.close();
            output.close();
            return false;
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
        return true;
    }
}
//? Filesystem is designed to mirror std::filesystem and add some usefull missing technologies
