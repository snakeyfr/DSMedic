// DS Medic - tools and replacement files from the DS Medic server.
//
// The server lists what it offers in tools.txt, which comes sealed (seal.h).
// Each file comes over plain HTTP from <server>tools/<file>, is checked
// against the size and SHA-1 in the list, and only then put in place (an old
// copy is kept as .bak).
//
// tools.txt (tools/tools.in in the source tree is one for a server of one's
// own; server/content/tools.json is the public server's):
//   [tools]
//   updated  = 2026-12-21
//   [tool]
//   id       = nds-bootstrap-release      letters, digits, - and _
//   name     = nds-bootstrap (release)    up to 39 characters
//   version  = 0.70.0                     optional
//   file     = nds-bootstrap-release.nds  on the server: <server>tools/<file>
//   size     = 524288                     bytes
//   sha1     = 40 hex digits
//   install  = /_nds/nds-bootstrap-release.nds
//   where    = any | sd | card            sd: the DSi's own SD card; card: a flashcart
//   console  = any | dsi | dsi-family | ds   dsi: DSi and DSi XL only (never a 3DS)
//   card     = optional: only on these flashcarts (words from the card's name,
//              | between alternatives), e.g. DSpico; implies where = card
//   kind     = file | installer           installer: a program the user runs afterwards
//   nand     = yes | no                   it changes the console's NAND when run
//                                         (default: yes for a DSi installer)
//   fixes    = words from result lines it fixes, | between alternatives
//   about    = what it is (more about lines are joined)
//   note     = shown after installing, e.g. how to run an installer
//   [link]     something DS Medic cannot put on the card itself: a guide, or
//              an archive for a PC. Its page opens on a phone with a QR code.
//   id, name, about, where, console, card, nand, fixes: as above
//   url      = https://...
//
//   tools.c        reads that list
//   tool_rules.c   what a file may be called and where it may go
//   tool_check.c   does it fit this console, and which problems does it fix?
//   download.c     a download that is checked before it replaces anything
// SPDX-License-Identifier: MIT
#ifndef DM_TOOLS_H
#define DM_TOOLS_H

#include "dm_common.h"
#include "hash.h"
#include "http.h"

#define DM_TOOLS_MAX 24
#define DM_TOOL_MAX_SIZE (32u * 1024u * 1024u)

typedef enum
{
    DM_TW_ANY = 0,
    DM_TW_SD,   // the DSi's own SD card
    DM_TW_CARD, // a flashcart's microSD card
} dm_tool_where;

typedef enum
{
    DM_TC_ANY = 0,
    DM_TC_DSI,        // DSi / DSi XL only, never a 3DS
    DM_TC_DSI_FAMILY, // DSi or 3DS family
    DM_TC_DS,         // DS / DS Lite only
} dm_tool_console;

typedef struct
{
    char id[24];
    char name[40];
    char version[16];
    char file[64];
    char install[96];
    char fixes[96];
    char card[32]; // only on these flashcarts ("" = any)
    char about[200];
    char note[200];
    char url[96]; // a [link]: this page instead of a file ("" for a tool)
    uint32_t size;
    uint8_t sha1[20];
    dm_tool_where where;
    dm_tool_console console;
    bool installer;
    bool writes_nand; // changes the NAND when the user runs it: a strong warning first
} dm_tool;

typedef struct
{
    int n;
    int skipped;           // blocks with a mistake
    char first_error[80];  // what was wrong with the first one
    char updated[16];
    dm_tool t[DM_TOOLS_MAX];
} dm_tools;

// Returns the number of usable tools and links.
int dm_tools_parse(dm_tools *out, const char *text, size_t len);
// A path DS Medic may install to: absolute, plain characters, no "..", not in
// DS Medic's own folder or the system folders of a hiyaCFW SD NAND.
bool dm_tool_path_ok(const char *install);
// A file name on the server: relative, plain characters, no "..".
bool dm_tool_file_ok(const char *file);
// An address for a [link]: https:// and plain characters.
bool dm_tool_url_ok(const char *url);
// 40 hex digits to 20 bytes.
bool dm_sha1_from_hex(const char *v, uint8_t out[20]);

typedef struct
{
    bool dsi_family;          // DSi / 3DS hardware
    bool is_3ds;
    bool on_dsi_sd;           // DS Medic's card is the DSi's own SD card
    bool has_storage;         // there is a card to write to
    const char *model;        // "Nintendo DS Lite"
    const char *storage_name; // "Flashcart (DLDI)"
} dm_tool_env;

typedef enum
{
    DM_TOOL_OK = 0,
    DM_TOOL_WRONG_CONSOLE,
    DM_TOOL_NOT_ON_3DS,
    DM_TOOL_NEEDS_DSI_SD, // goes on the DSi's SD card, DS Medic runs from a flashcart
    DM_TOOL_NEEDS_CARD,   // goes on a flashcart, DS Medic runs from the DSi's SD card
    DM_TOOL_NO_STORAGE,
} dm_tool_verdict;

// Whether the tool can be installed here; why says what to do instead. For a
// link: whether what it leads to is meant for this console and card.
dm_tool_verdict dm_tool_check(const dm_tool *t, const dm_tool_env *env, char *why, size_t len);
// Whether a result line is one the tool fixes (its "fixes" words or its path).
bool dm_tool_fixes_line(const dm_tool *t, const char *line);
// "4.1 MB", "512 KB"
void dm_tool_size(char *out, size_t len, uint32_t bytes);

// ---- downloads ------------------------------------------------------------------------------

// A file as it comes from the server: bigger than 4 KB, so keep it off the
// stack.
typedef struct
{
    dm_http_in http; // http.status, http.body (bytes so far)
    uint32_t limit;  // most body bytes accepted
    dm_sha1_ctx sha;
    dm_http_body_fn write;
    void *ctx;
    const char *error; // why it stopped, NULL while fine
} dm_dl;

// Reads an HTTP answer as it arrives; its body goes to write() and into a
// SHA-1.
void dm_dl_init(dm_dl *d, uint32_t limit, dm_http_body_fn write, void *ctx);
bool dm_dl_feed(dm_dl *d, const void *data, uint32_t len); // false = stop: complete, or an error
// After the connection ended: true when a whole 200 answer arrived.
bool dm_dl_finish(dm_dl *d, uint8_t sha1[20]);

#endif // DM_TOOLS_H
