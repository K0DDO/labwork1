#include <iostream>
#include <fstream>
#include <cstring>
#include <cctype>

static const int kMaxPairs = 1024;
static const int kMaxLen = 100; // key/value max length

struct KeyValue {
    char key[kMaxLen + 1];
    char value[kMaxLen + 1];
};

struct Options {
    const char* templatePath;
    const char* dataPath;
    const char* outputPath; // optional, may be nullptr
};

static bool StartsWith(const char* s, const char* prefix) {
    if (!s || !prefix) return false;
    while (*prefix) {
        if (*s != *prefix) return false;
        ++s;
        ++prefix;
    }
    return true;
}

static char* TrimInPlace(char* s) {
    if (!s) return s;
    while (*s && std::isspace(static_cast<unsigned char>(*s))) ++s;
    if (*s == '\0') return s;
    char* end = s + std::strlen(s);
    while (end > s && std::isspace(static_cast<unsigned char>(*(end - 1)))) --end;
    *end = '\0';
    return s;
}

static bool IsValidWord(const char* s) {
    if (!s) return false;
    if (*s == '\0') return false;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
        if (!(std::isalnum(*p) || *p == '_')) return false;
    }
    return true;
}

static int ParseArgs(int argc, char** argv, Options& out) {
    out.templatePath = nullptr;
    out.dataPath = nullptr;
    out.outputPath = nullptr;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (!arg) return 2;

        if (std::strcmp(arg, "-t") == 0) {
            if (i + 1 >= argc) return 2;
            out.templatePath = argv[++i];
        } else if (std::strcmp(arg, "-d") == 0) {
            if (i + 1 >= argc) return 2;
            out.dataPath = argv[++i];
        } else if (std::strcmp(arg, "-o") == 0) {
            if (i + 1 >= argc) return 2;
            out.outputPath = argv[++i];
        } else if (StartsWith(arg, "--template=")) {
            const char* v = arg + std::strlen("--template=");
            if (*v == '\0') return 2;
            out.templatePath = v;
        } else if (StartsWith(arg, "--data=")) {
            const char* v = arg + std::strlen("--data=");
            if (*v == '\0') return 2;
            out.dataPath = v;
        } else if (StartsWith(arg, "--output=")) {
            const char* v = arg + std::strlen("--output=");
            if (*v == '\0') return 2;
            out.outputPath = v;
        } else {
            return 2;
        }
    }

    if (!out.templatePath || !out.dataPath) return 2;
    return 0;
}

static int FindKeyIndex(const KeyValue* kv, int count, const char* key) {
    for (int i = 0; i < count; ++i) {
        if (std::strcmp(kv[i].key, key) == 0) return i;
    }
    return -1;
}

static int UpsertPair(KeyValue* kv, int& count, const char* key, const char* value) {
    int idx = FindKeyIndex(kv, count, key);
    if (idx < 0) {
        if (count >= kMaxPairs) return 5;
        idx = count++;
        std::strncpy(kv[idx].key, key, kMaxLen);
        kv[idx].key[kMaxLen] = '\0';
    }
    std::strncpy(kv[idx].value, value, kMaxLen);
    kv[idx].value[kMaxLen] = '\0';
    return 0;
}

static int LoadDataFile(const char* path, KeyValue* kv, int& count) {
    count = 0;

    std::ifstream in(path);
    if (!in.is_open()) return 3;

    char lineBuf[512];
    while (in.getline(lineBuf, sizeof(lineBuf))) {
        char* line = TrimInPlace(lineBuf);
        if (*line == '\0') continue;
        if (*line == '#') continue;
        if (line[0] == '/' && line[1] == '/') continue;

        char* eq = std::strchr(line, '=');
        if (!eq) return 5;

        *eq = '\0';
        char* left = TrimInPlace(line);
        char* right = TrimInPlace(eq + 1);

        if (*left == '\0') return 5;
        if (std::strlen(left) > kMaxLen) return 5;
        if (std::strlen(right) > kMaxLen) return 5;

        if (!IsValidWord(left)) return 5;
        if (*right != '\0' && !IsValidWord(right)) return 5;

        int rc = UpsertPair(kv, count, left, right);
        if (rc != 0) return rc;
    }

    if (!in.eof() && in.fail()) return 3;
    return 0;
}

static const char* LookupValue(const KeyValue* kv, int count, const char* key) {
    int idx = FindKeyIndex(kv, count, key);
    if (idx < 0) return nullptr;
    return kv[idx].value;
}

static int ProcessTemplate(std::istream& in, std::ostream& out, const KeyValue* kv, int count) {
    int c;
    while ((c = in.get()) != EOF) {
        if (c == '{') {
            int p = in.peek();
            if (p == '{') {
                in.get(); // consume second '{'

                char rawKey[256];
                int len = 0;
                bool closed = false;

                while (true) {
                    int ch = in.get();
                    if (ch == EOF) return 4; // unclosed
                    if (ch == '}') {
                        int p2 = in.peek();
                        if (p2 == '}') {
                            in.get(); // consume second '}'
                            closed = true;
                            break;
                        }
                        return 4; // malformed braces inside placeholder
                    }
                    if (len >= static_cast<int>(sizeof(rawKey) - 1)) return 5;
                    rawKey[len++] = static_cast<char>(ch);
                }

                if (!closed) return 4;
                rawKey[len] = '\0';

                char* key = TrimInPlace(rawKey);
                if (*key == '\0') return 4;
                if (std::strlen(key) > kMaxLen) return 5;
                if (!IsValidWord(key)) return 5;

                const char* value = LookupValue(kv, count, key);
                if (!value) return 1;

                out << value;
                if (!out.good()) return 3;
                continue;
            }

            out.put('{');
            if (!out.good()) return 3;
            continue;
        }

        if (c == '}') {
            int p = in.peek();
            if (p == '}') return 4; // unexpected closing braces
            out.put('}');
            if (!out.good()) return 3;
            continue;
        }

        out.put(static_cast<char>(c));
        if (!out.good()) return 3;
    }

    if (!in.eof() && in.fail()) return 3;
    return 0;
}

int main(int argc, char** argv) {
    Options opt{};
    int rc = ParseArgs(argc, argv, opt);
    if (rc != 0) return rc;

    KeyValue kv[kMaxPairs];
    int count = 0;
    rc = LoadDataFile(opt.dataPath, kv, count);
    if (rc != 0) return rc;

    std::ifstream tmpl(opt.templatePath);
    if (!tmpl.is_open()) return 3;

    if (opt.outputPath) {
        std::ofstream out(opt.outputPath);
        if (!out.is_open()) return 3;
        rc = ProcessTemplate(tmpl, out, kv, count);
        if (rc != 0) return rc;
    } else {
        rc = ProcessTemplate(tmpl, std::cout, kv, count);
        if (rc != 0) return rc;
    }

    return 0;
}
