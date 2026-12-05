#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void config_defaults(Config *config)
{
    memset(config, 0, sizeof(*config));
    config->global = (DockPerfGlobal){
        .enabled = 1, .log = 1, .diag = 0, .interval_ms = 1000, .soc_limit_c = 75, .soc_resume_c = 65,
    };
    // Off until the user turns it on: installed, DockPerf changes nothing.
    config->defaults = (DockPerfProfile){
        .key = { .kind = DockPerfKey_Default },
        .set_mask = DockPerfField_All,
        .mode = DockPerfMode_System,
        .notify = 1,
        .gpu_hz = GPU_MAX_HZ,
        .mem_hz = MEM_MAX_HZ,
    };
    config->test = (TestConfig){
        .hook = HookSpoof, .hook_method = DockPerfHookMethod_Auto,
        .spoof_op = 1, .spoof_perf = 1, .inject = 1,
    };
}

static char *trim(char *value)
{
    while (isspace((unsigned char)*value))
        value++;
    char *end = value + strlen(value);
    while (end > value && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return value;
}

static bool parse_u32(const char *value, unsigned long minimum, unsigned long maximum, uint32_t *out)
{
    char *end;
    errno = 0;
    unsigned long long number = strtoull(value, &end, 10);
    if (!isdigit((unsigned char)*value) || *end || errno || number < minimum || number > maximum)
        return false;
    *out = (uint32_t)number;
    return true;
}

static bool parse_flag(const char *value, unsigned char *out)
{
    uint32_t number;
    if (!parse_u32(value, 0, 1, &number))
        return false;
    *out = (unsigned char)number;
    return true;
}

// A rate of 0 means the system's; any other must be at least 100 MHz.
static bool parse_hz(const char *value, uint32_t maximum, uint32_t *out)
{
    uint32_t number;
    if (!parse_u32(value, 0, maximum, &number) || (number && number < 100000000u))
        return false;
    *out = number;
    return true;
}

static bool parse_choice(const char *value, const char *const *names, unsigned count, unsigned char *out)
{
    for (unsigned i = 0; i < count; i++) {
        if (!strcmp(value, names[i])) {
            *out = (unsigned char)i;
            return true;
        }
    }
    return false;
}

static const char *const mode_names[] = { "system", "docked", "handheld" };
static const char *const hook_names[] = { "none", "log", "spoof" };
static const char *const method_names[] = { "auto", "slot", "code" };
static const char *const mailbox_names[] = { "dmnt", "poll" };
static const char *const identify_names[] = { "ldr", "module" };
static const char *const force_names[] = { "none", "docked", "handheld" };
#define COUNT(a) (unsigned)(sizeof(a) / sizeof((a)[0]))

const char *config_mode_name(unsigned mode)
{
    return mode < COUNT(mode_names) ? mode_names[mode] : "invalid";
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// A build ID: 1 to 64 hex digits, an even count; only the first 16 bytes are kept and
// trailing zero bytes may be left out, as Kaihen's IPS file names allow.
static bool parse_build_key(const char *text, DockPerfKey *key)
{
    size_t length = strlen(text);
    if (!length || length > 64 || length % 2)
        return false;
    memset(key, 0, sizeof(*key));
    key->kind = DockPerfKey_Build;
    for (size_t i = 0; i < length; i += 2) {
        int high = hex_digit(text[i]), low = hex_digit(text[i + 1]);
        if (high < 0 || low < 0)
            return false;
        if (i / 2 < DOCKPERF_BUILD_ID_SIZE)
            key->key[i / 2] = (unsigned char)(high << 4 | low);
    }
    return true;
}

static bool parse_program_key(const char *text, DockPerfKey *key)
{
    if (strlen(text) != 16)
        return false;
    unsigned long long id = 0;
    for (int i = 0; i < 16; i++) {
        int digit = hex_digit(text[i]);
        if (digit < 0)
            return false;
        id = id << 4 | (unsigned)digit;
    }
    if (!id)
        return false;
    memset(key, 0, sizeof(*key));
    key->kind = DockPerfKey_Program;
    memcpy(key->key, &id, sizeof(id));
    return true;
}

void config_format_key(const DockPerfKey *key, char *out, size_t size)
{
    if (key->kind == DockPerfKey_Program) {
        unsigned long long id;
        memcpy(&id, key->key, sizeof(id));
        snprintf(out, size, "game.%016llX", id);
    } else if (key->kind == DockPerfKey_Build) {
        int last = DOCKPERF_BUILD_ID_SIZE - 1;
        while (last > 0 && !key->key[last])
            last--;
        size_t used = (size_t)snprintf(out, size, "build.");
        for (int i = 0; i <= last && used + 2 < size; i++)
            used += (size_t)snprintf(out + used, size - used, "%02X", key->key[i]);
    } else {
        snprintf(out, size, "default");
    }
}

typedef enum { SectionNone, SectionGlobal, SectionDefault, SectionException, SectionTest, SectionUnknown } SectionKind;

typedef struct {
    SectionKind kind;
    bool bad;
    Config saved;          // the values before this section, put back when it turns out bad
    DockPerfProfile profile; // an exception being read
} Section;

static void finish_section(Section *section, Config *config, ConfigReport *report)
{
    if (section->kind == SectionNone || section->kind == SectionUnknown)
        return;
    if (section->kind == SectionGlobal && !section->bad && !config_global_valid(&config->global))
        section->bad = true;
    if (section->bad) {
        report->bad_sections++;
        if (section->kind != SectionException)
            *config = section->saved;
        return;
    }
    if (section->kind == SectionException && !config_set_profile(config, &section->profile))
        report->bad_sections++;
}

static bool profile_key(DockPerfProfile *profile, const char *key, const char *value, bool *known)
{
    *known = true;
    if (!strcmp(key, "mode")) {
        profile->set_mask |= DockPerfField_Mode;
        return parse_choice(value, mode_names, COUNT(mode_names), &profile->mode);
    }
    if (!strcmp(key, "notify")) {
        profile->set_mask |= DockPerfField_Notify;
        return parse_flag(value, &profile->notify);
    }
    if (!strcmp(key, "cpu_hz")) {
        profile->set_mask |= DockPerfField_Cpu;
        return parse_hz(value, CPU_MAX_HZ, &profile->cpu_hz);
    }
    if (!strcmp(key, "gpu_hz")) {
        profile->set_mask |= DockPerfField_Gpu;
        return parse_hz(value, GPU_MAX_HZ, &profile->gpu_hz);
    }
    if (!strcmp(key, "mem_hz")) {
        profile->set_mask |= DockPerfField_Mem;
        return parse_hz(value, MEM_MAX_HZ, &profile->mem_hz);
    }
    *known = false;
    return true;
}

static bool global_key(DockPerfGlobal *global, const char *key, const char *value, bool *known)
{
    *known = true;
    if (!strcmp(key, "enabled"))
        return parse_flag(value, &global->enabled);
    if (!strcmp(key, "log"))
        return parse_flag(value, &global->log);
    if (!strcmp(key, "diag"))
        return parse_flag(value, &global->diag);
    if (!strcmp(key, "interval_ms"))
        return parse_u32(value, 250, 10000, &global->interval_ms);
    if (!strcmp(key, "soc_limit_c"))
        return parse_u32(value, 50, 90, &global->soc_limit_c);
    if (!strcmp(key, "soc_resume_c"))
        return parse_u32(value, 40, 89, &global->soc_resume_c);
    *known = false;
    return true;
}

static bool test_key(TestConfig *test, const char *key, const char *value, bool *known)
{
    *known = true;
    if (!strcmp(key, "hook"))
        return parse_choice(value, hook_names, COUNT(hook_names), &test->hook);
    if (!strcmp(key, "hook_method"))
        return parse_choice(value, method_names, COUNT(method_names), &test->hook_method);
    if (!strcmp(key, "spoof_op"))
        return parse_flag(value, &test->spoof_op);
    if (!strcmp(key, "spoof_perf"))
        return parse_flag(value, &test->spoof_perf);
    if (!strcmp(key, "inject"))
        return parse_flag(value, &test->inject);
    if (!strcmp(key, "mailbox"))
        return parse_choice(value, mailbox_names, COUNT(mailbox_names), &test->poll);
    if (!strcmp(key, "identify"))
        return parse_choice(value, identify_names, COUNT(identify_names), &test->identify_module);
    if (!strcmp(key, "force_mode"))
        return parse_choice(value, force_names, COUNT(force_names), &test->force);
    *known = false;
    return true;
}

void config_parse(FILE *file, Config *config, ConfigReport *report)
{
    char line[256];
    unsigned number = 0;
    Section section = { .kind = SectionNone };
    while (fgets(line, sizeof(line), file)) {
        number++;
        const bool whole = strchr(line, '\n') || feof(file);
        if (!whole) {
            // Skip the rest of an overlong line; it is invalid.
            int c;
            while ((c = fgetc(file)) != EOF && c != '\n')
                ;
        }
        line[strcspn(line, "#;")] = '\0';
        char *text = trim(line);
        if (!*text && whole)
            continue;
        if (whole && text[0] == '[') {
            finish_section(&section, config, report);
            size_t length = strlen(text);
            section = (Section){ .kind = SectionUnknown, .saved = *config };
            if (length < 2 || text[length - 1] != ']') {
                section.kind = SectionUnknown;
                report->unknown_keys++;
                continue;
            }
            text[length - 1] = '\0';
            char *name = trim(text + 1);
            if (!strcmp(name, "global"))
                section.kind = SectionGlobal;
            else if (!strcmp(name, "default"))
                section.kind = SectionDefault;
            else if (!strcmp(name, "test"))
                section.kind = SectionTest;
            else if (!strncmp(name, "build.", 6) || !strncmp(name, "game.", 5)) {
                section.kind = SectionException;
                const bool ok = name[0] == 'b' ? parse_build_key(name + 6, &section.profile.key)
                                               : parse_program_key(name + 5, &section.profile.key);
                if (!ok) {
                    section.bad = true;
                    if (!report->first_bad_line)
                        report->first_bad_line = number;
                }
            } else
                report->unknown_keys++;
            continue;
        }
        if (section.kind == SectionUnknown || section.kind == SectionNone)
            continue;
        char *value = whole ? strchr(text, '=') : NULL;
        bool ok = value != NULL, known = true;
        if (ok) {
            *value++ = '\0';
            char *key = trim(text);
            value = trim(value);
            switch (section.kind) {
                case SectionGlobal: ok = global_key(&config->global, key, value, &known); break;
                case SectionDefault: {
                    DockPerfProfile *profile = &config->defaults;
                    ok = profile_key(profile, key, value, &known);
                    profile->set_mask = DockPerfField_All;
                    break;
                }
                case SectionException: ok = profile_key(&section.profile, key, value, &known); break;
                case SectionTest: ok = test_key(&config->test, key, value, &known); break;
                default: break;
            }
        }
        if (!known)
            report->unknown_keys++;
        if (!ok) {
            section.bad = true;
            if (!report->first_bad_line)
                report->first_bad_line = number;
        }
    }
    finish_section(&section, config, report);
}

void config_load(const char *path, Config *config, ConfigReport *report)
{
    char temp[256];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    config_defaults(config);
    *report = (ConfigReport){ 0 };
    FILE *file = fopen(path, "r");
    if (!file && errno == ENOENT) {
        file = fopen(temp, "r");
        report->from_temp = file != NULL;
    }
    if (!file) {
        report->status = errno == ENOENT ? 0 : -1;
        return;
    }
    config_parse(file, config, report);
    report->status = ferror(file) ? -1 : 1;
    fclose(file);
}

static void write_profile_fields(FILE *file, const DockPerfProfile *profile)
{
    if (profile->set_mask & DockPerfField_Mode)
        fprintf(file, "mode = %s\n", config_mode_name(profile->mode));
    if (profile->set_mask & DockPerfField_Cpu)
        fprintf(file, "cpu_hz = %u\n", (unsigned)profile->cpu_hz);
    if (profile->set_mask & DockPerfField_Gpu)
        fprintf(file, "gpu_hz = %u\n", (unsigned)profile->gpu_hz);
    if (profile->set_mask & DockPerfField_Mem)
        fprintf(file, "mem_hz = %u\n", (unsigned)profile->mem_hz);
    if (profile->set_mask & DockPerfField_Notify)
        fprintf(file, "notify = %u\n", profile->notify);
}

bool config_write(FILE *file, const Config *config)
{
    const DockPerfGlobal *g = &config->global;
    const TestConfig *t = &config->test;
    fprintf(file,
            "; DockPerf settings. The backend writes this file when the frontend changes it.\n"
            "; mode: system (DockPerf changes nothing), docked or handheld. Rates in Hz, 0 = the system's.\n"
            "[global]\nenabled = %u\nlog = %u\ndiag = %u\ninterval_ms = %u\nsoc_limit_c = %u\nsoc_resume_c = %u\n\n",
            g->enabled, g->log, g->diag, (unsigned)g->interval_ms, (unsigned)g->soc_limit_c,
            (unsigned)g->soc_resume_c);
    fputs("[default]\n", file);
    write_profile_fields(file, &config->defaults);
    for (unsigned i = 0; i < config->exception_count; i++) {
        char name[64];
        config_format_key(&config->exceptions[i].key, name, sizeof(name));
        fprintf(file, "\n[%s]\n", name);
        write_profile_fields(file, &config->exceptions[i]);
    }
    TestConfig defaults;
    {
        Config fresh;
        config_defaults(&fresh);
        defaults = fresh.test;
    }
    if (memcmp(t, &defaults, sizeof(defaults))) {
        fprintf(file,
                "\n[test]\nhook = %s\nhook_method = %s\nspoof_op = %u\nspoof_perf = %u\ninject = %u\n"
                "mailbox = %s\nidentify = %s\nforce_mode = %s\n",
                hook_names[t->hook % 3], method_names[t->hook_method % 3], t->spoof_op, t->spoof_perf,
                t->inject, mailbox_names[t->poll & 1], identify_names[t->identify_module & 1],
                force_names[t->force % 3]);
    }
    return !ferror(file);
}

bool config_save(const char *path, const Config *config)
{
    char temp[256];
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE *file = fopen(temp, "w");
    if (!file)
        return false;
    bool ok = config_write(file, config);
    ok = fclose(file) == 0 && ok;
    if (!ok) {
        unlink(temp);
        return false;
    }
    // FS's rename does not replace a file. Between these two calls the loader reads path.tmp.
    if (unlink(path) != 0 && errno != ENOENT)
        return false;
    return rename(temp, path) == 0;
}

static bool same_key(const DockPerfKey *a, const DockPerfKey *b)
{
    return a->kind == b->kind && !memcmp(a->key, b->key, sizeof(a->key));
}

int config_find(const Config *config, const DockPerfKey *key)
{
    for (unsigned i = 0; i < config->exception_count; i++) {
        if (same_key(&config->exceptions[i].key, key))
            return (int)i;
    }
    return -1;
}

static void apply(DockPerfProfile *out, const DockPerfProfile *exception)
{
    const uint32_t mask = exception->set_mask;
    if (mask & DockPerfField_Mode)
        out->mode = exception->mode;
    if (mask & DockPerfField_Notify)
        out->notify = exception->notify;
    if (mask & DockPerfField_Cpu)
        out->cpu_hz = exception->cpu_hz;
    if (mask & DockPerfField_Gpu)
        out->gpu_hz = exception->gpu_hz;
    if (mask & DockPerfField_Mem)
        out->mem_hz = exception->mem_hz;
}

void config_resolve(const Config *config, const unsigned char *build_id, unsigned long long program_id,
                    DockPerfProfile *out, unsigned char *source)
{
    *out = config->defaults;
    *source = DockPerfKey_Default;
    DockPerfKey key = { .kind = DockPerfKey_Program };
    memcpy(key.key, &program_id, sizeof(program_id));
    int index = program_id ? config_find(config, &key) : -1;
    if (index >= 0) {
        apply(out, &config->exceptions[index]);
        *source = DockPerfKey_Program;
    }
    if (build_id) {
        static const unsigned char zero[DOCKPERF_BUILD_ID_SIZE];
        if (memcmp(build_id, zero, sizeof(zero))) {
            key = (DockPerfKey){ .kind = DockPerfKey_Build };
            memcpy(key.key, build_id, DOCKPERF_BUILD_ID_SIZE);
            index = config_find(config, &key);
            if (index >= 0) {
                apply(out, &config->exceptions[index]);
                *source = DockPerfKey_Build;
            }
        }
    }
    out->key = (DockPerfKey){ .kind = *source };
    out->set_mask = DockPerfField_All;
}

bool config_profile_valid(const DockPerfProfile *profile)
{
    const uint32_t mask = profile->set_mask;
    if (profile->key.kind > DockPerfKey_Program || (mask & ~(uint32_t)DockPerfField_All))
        return false;
    if (profile->key.kind == DockPerfKey_Program) {
        static const unsigned char zero[DOCKPERF_BUILD_ID_SIZE];
        if (!memcmp(profile->key.key, zero, 8) || memcmp(profile->key.key + 8, zero, 8))
            return false;
    }
    if ((mask & DockPerfField_Mode) && profile->mode > DockPerfMode_Handheld)
        return false;
    if ((mask & DockPerfField_Notify) && profile->notify > 1)
        return false;
    const struct { uint32_t field, hz, max; } rates[] = {
        { DockPerfField_Cpu, profile->cpu_hz, CPU_MAX_HZ },
        { DockPerfField_Gpu, profile->gpu_hz, GPU_MAX_HZ },
        { DockPerfField_Mem, profile->mem_hz, MEM_MAX_HZ },
    };
    for (unsigned i = 0; i < COUNT(rates); i++) {
        if ((mask & rates[i].field) && (rates[i].hz > rates[i].max ||
                                        (rates[i].hz && rates[i].hz < 100000000u)))
            return false;
    }
    return true;
}

bool config_global_valid(const DockPerfGlobal *global)
{
    return global->enabled <= 1 && global->log <= 1 && global->diag <= 1 &&
           global->interval_ms >= 250 && global->interval_ms <= 10000 &&
           global->soc_limit_c >= 50 && global->soc_limit_c <= 90 &&
           global->soc_resume_c >= 40 && global->soc_resume_c < global->soc_limit_c;
}

bool config_set_profile(Config *config, const DockPerfProfile *profile)
{
    if (!config_profile_valid(profile))
        return false;
    if (profile->key.kind == DockPerfKey_Default) {
        DockPerfProfile defaults = config->defaults;
        apply(&defaults, profile);
        config->defaults = defaults;
        config->defaults.key = (DockPerfKey){ .kind = DockPerfKey_Default };
        config->defaults.set_mask = DockPerfField_All;
        return true;
    }
    int index = config_find(config, &profile->key);
    if (index < 0) {
        if (config->exception_count >= CONFIG_MAX_EXCEPTIONS)
            return false;
        index = (int)config->exception_count++;
    }
    config->exceptions[index] = *profile;
    memset(config->exceptions[index].reserved, 0, sizeof(profile->reserved));
    return true;
}

bool config_delete_profile(Config *config, const DockPerfKey *key)
{
    const int index = config_find(config, key);
    if (index < 0)
        return false;
    memmove(&config->exceptions[index], &config->exceptions[index + 1],
            (config->exception_count - (unsigned)index - 1) * sizeof(config->exceptions[0]));
    config->exception_count--;
    // Unused slots stay zero, so that equal settings compare equal.
    memset(&config->exceptions[config->exception_count], 0, sizeof(config->exceptions[0]));
    return true;
}
