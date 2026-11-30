#include "hmi_upload_contract.h"

#include <ctype.h>
#include <string.h>

typedef struct {
    const char *domain;
    const char *dir;
} hmi_upload_domain_t;

static const hmi_upload_domain_t s_domains[] = {
    {"help", "help"},
    {"lessons", "lessons"},
    {"tests", "tests"},
    {"recipes", "recipes"},
    {"imports", "history/imports"},
};

const char *hmi_upload_domain_dir(const char *domain)
{
    if (!domain || !domain[0]) return NULL;
    for (size_t i = 0; i < sizeof(s_domains) / sizeof(s_domains[0]); ++i) {
        if (strcmp(domain, s_domains[i].domain) == 0) return s_domains[i].dir;
    }
    return NULL;
}

bool hmi_upload_domain_allowed(const char *domain)
{
    return hmi_upload_domain_dir(domain) != NULL;
}

bool hmi_upload_path_allowed(const char *rel)
{
    if (!rel || !rel[0] || rel[0] == '/' || rel[0] == '\\') return false;
    if (strstr(rel, "..")) return false;
    if (strchr(rel, ':')) return false;

    size_t n = strlen(rel);
    if (n < 4 || n > 120) return false;
    if (rel[n - 1] == '/' || rel[n - 1] == '.') return false;
    bool prev_slash = false;
    for (const unsigned char *p = (const unsigned char *)rel; *p; ++p) {
        if (*p < 32 || *p == '\\') return false;
        if (*p == '/') {
            if (prev_slash) return false; /* no empty path segments */
            prev_slash = true;
            continue;
        }
        prev_slash = false;
        if (!isalnum(*p) && *p != '_' && *p != '-' && *p != '.') return false;
    }

    static const char *const extensions[] = {
        ".json", ".csv", ".txt", ".md", ".png", ".jpg", ".jpeg", ".svg",
    };
    const char *ext = strrchr(rel, '.');
    if (!ext) return false;
    for (size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); ++i) {
        if (strcmp(ext, extensions[i]) == 0) return true;
    }
    return false;
}

bool hmi_upload_size_allowed(size_t size)
{
    return size > 0 && size <= HMI_UPLOAD_FILE_MAX;
}

bool hmi_upload_chunk_allowed(size_t len)
{
    return len > 0 && len <= HMI_UPLOAD_CHUNK_MAX;
}

bool hmi_upload_id_allowed(const char *id)
{
    if (!id || strlen(id) != HMI_UPLOAD_ID_LEN) return false;
    if (id[0] != 'u' || id[1] != 'p') return false;
    for (size_t i = 2; i < HMI_UPLOAD_ID_LEN; ++i) {
        if (!isdigit((unsigned char)id[i])) return false;
    }
    return true;
}
