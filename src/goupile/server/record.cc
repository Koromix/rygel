// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#include "lib/native/base/base.hh"
#include "config.hh"
#include "domain.hh"
#include "file.hh"
#include "goupile.hh"
#include "instance.hh"
#include "message.hh"
#include "record.hh"
#include "lib/native/wrap/sqlite.hh"
#include "user.hh"
#include "vendor/sqlite3mc/sqlite3mc.h"
#include "vm.hh"
#include "lib/native/request/smtp.hh"
#include "lib/native/wrap/json.hh"
#include "vendor/libsodium/src/libsodium/include/sodium.h"

namespace K {

struct RecordFilter {
    const char *single_tid = nullptr;

    int64_t audit_anchor = -1;
    bool allow_deleted = false;
    bool use_claims = false;

    int64_t min_thread = -1;
    int64_t min_anchor = -1;

    bool read_data = false;
};

struct RecordInfo {
    int64_t t = -1;
    const char *tid = nullptr;
    const char *counters = nullptr;
    const char *secrets = nullptr;
    bool locked = false;
    int64_t sequence = -1;
    const char *hid = nullptr;

    int64_t e = -1;
    const char *eid = nullptr;
    bool deleted = false;
    int64_t anchor = -1;
    int64_t ctime = -1;
    int64_t mtime = -1;
    const char *store = nullptr;
    Span<const char> tags = {};

    const char *summary = nullptr;
    Span<const char> data = {};
};

class RecordWalker {
    int64_t now;

    sq_Statement stmt;
    bool read_data = false;

    bool step = false;
    RecordInfo cursor;

public:
    RecordWalker() : now(GetUnixTime()) {}

    // Make sure tags are safe and can't lead to SQL injection before calling this function
    bool Prepare(InstanceHolder *instance, int64_t userid, const RecordFilter &filter);

    bool Next();
    bool NextInThread();

    const RecordInfo *GetCursor() const { return &cursor; }
    bool IsValid() const { return stmt.IsValid(); }

private:
    bool Step();
};

struct DataConstraint {
    const char *key = nullptr;
    bool exists = false;
    bool unique = false;
};

struct FragmentInfo {
    int64_t fs = -1;
    const char *eid = nullptr;
    const char *store = nullptr;
    int64_t anchor = -1;
    const char *hid = nullptr;
    const char *summary = nullptr;
    bool has_data = false;
    Span<const char> data = {};
    HeapArray<const char *> tags;
};

struct ImportEntry {
    const char *store = nullptr;
    Span<const char> data = {};
};

struct ImportData {
    const char *fid;
    bool draft;
    HeapArray<ImportEntry> entries;
};

struct CounterInfo {
    const char *key = nullptr;
    int max = 0;
    bool randomize = false;
    bool secret = false;
};

struct CounterResult {
    const char *key = nullptr;
    int value = 0;
};

struct SignupInfo {
    bool enable = false;

    const char *url = nullptr;
    const char *to = nullptr;
    const char *subject = nullptr;
    Span<const char> html = nullptr;
    Span<const char> text = nullptr;
};

struct ScheduleInfo {
    const char *store = nullptr;

    const char *url = nullptr;
    const char *date = nullptr;
    int period = 0;
    int count = 0;
    const char *to = nullptr;
    const char *subject = nullptr;
    Span<const char> html = nullptr;
    Span<const char> text = nullptr;
};

struct BlobInfo {
    const char *sha256 = nullptr;
    const char *name = nullptr;
};

static bool CheckTag(Span<const char> tag)
{
    const auto test_char = [](char c) { return IsAsciiAlphaOrDigit(c) || c == '_'; };

    if (!tag.len) {
        LogError("Tag name cannot be empty");
        return false;
    }
    if (!std::all_of(tag.begin(), tag.end(), test_char)) {
        LogError("Tag names must only contain alphanumeric or '_' characters");
        return false;
    }

    return true;
}

static bool CheckULID(Span<const char> str)
{
    const auto test_char = [](char c) { return IsAsciiDigit(c) || (c >= 'A' && c <= 'Z'); };

    if (str.len != 26 || !std::all_of(str.begin(), str.end(), test_char)) {
        LogError("Malformed ULID value '%1'", str);
        return false;
    }

    return true;
}

static bool CheckKey(Span<const char> key)
{
    const auto test_char = [](char c) { return IsAsciiAlphaOrDigit(c) || c == '_'; };

    if (!key.len) {
        LogError("Empty key is not allowed");
        return false;
    }
    if (!std::all_of(key.begin(), key.end(), test_char)) {
        LogError("Invalid key characters");
        return false;
    }
    if (StartsWith(key, "__")) {
        LogError("Keys must not start with '__'");
        return false;
    }

    return true;
}

static bool CheckSha256(Span<const char> sha256)
{
    const auto test_char = [](char c) { return (c >= 'A' && c <= 'Z') || IsAsciiDigit(c); };

    if (sha256.len != 64) {
        LogError("Malformed SHA256 (incorrect length)");
        return false;
    }
    if (!std::all_of(sha256.begin(), sha256.end(), test_char)) {
        LogError("Malformed SHA256 (unexpected character)");
        return false;
    }

    return true;
}

static bool CheckDate(Span<const char> str)
{
    if (str.len != 10)
        goto invalid;

    if (!IsAsciiDigit(str[0]) || !IsAsciiDigit(str[1]) || !IsAsciiDigit(str[2]) || !IsAsciiDigit(str[3]))
        goto invalid;
    if (!IsAsciiDigit(str[5]) || !IsAsciiDigit(str[6]))
        goto invalid;
    if (!IsAsciiDigit(str[8]) || !IsAsciiDigit(str[9]))
        goto invalid;
    if (str[4] != '-' || str[7] != '-')
        goto invalid;

    return true;

invalid:
    LogError("Invalid date format");
    return false;
}

bool RecordWalker::Prepare(InstanceHolder *instance, int64_t userid, const RecordFilter &filter)
{
    LocalArray<char, 2048> sql;

    if (filter.audit_anchor < 0) {
        sql.len += Fmt(sql.TakeAvailable(),
                       R"(SELECT t.thread AS t, t.tid, t.counters, t.secrets,
                                 IFNULL(t.lock, -1), IFNULL(t.sequence, -1), t.hid,
                                 e.rowid AS e, e.eid, e.deleted, e.anchor, e.ctime, e.mtime,
                                 e.store, e.summary, e.tags AS tags,
                                 IIF(?6 = 1, e.data, NULL) AS data
                          FROM rec_threads t
                          INNER JOIN rec_entries e ON (e.tid = t.tid)
                          WHERE 1=1)").len;

        if (filter.single_tid) {
            sql.len += Fmt(sql.TakeAvailable(), " AND t.tid = ?1").len;
        }
        if (!filter.allow_deleted) {
            sql.len += Fmt(sql.TakeAvailable(), " AND e.deleted = 0").len;
        }
        if (filter.use_claims) {
            sql.len += Fmt(sql.TakeAvailable(), " AND t.tid IN (SELECT tid FROM ins_claims WHERE userid = ?2)").len;
        }
        if (filter.min_thread >= 0) {
            sql.len += Fmt(sql.TakeAvailable(), " AND t.thread >= ?4").len;
        }
        if (filter.min_anchor >= 0) {
            sql.len += Fmt(sql.TakeAvailable(), " AND t.tid IN (SELECT tid FROM rec_entries WHERE e.anchor >= ?5)").len;
        }

        sql.len += Fmt(sql.TakeAvailable(), " ORDER BY t.hid ASC NULLS LAST, t.thread, e.store").len;
    } else {
        K_ASSERT(!filter.single_tid);
        K_ASSERT(!filter.use_claims);

        sql.len += Fmt(sql.TakeAvailable(),
                       R"(WITH RECURSIVE rec (idx, eid, anchor, mtime, summary, tags, data) AS (
                              SELECT 1, eid, anchor, mtime, summary, tags, data
                                  FROM rec_fragments
                                  WHERE (tid = ?1 OR ?1 IS NULL) AND
                                        anchor <= ?3 AND previous IS NULL
                              UNION ALL
                              SELECT rec.idx + 1, f.eid, f.anchor, f.mtime, f.summary, f.tags,
                                  IIF(?6 = 1, json_patch(rec.data, f.data), NULL) AS data
                                  FROM rec_fragments f, rec
                                  WHERE f.anchor <= ?3 AND f.previous = rec.anchor
                              ORDER BY anchor
                          )
                          SELECT t.thread AS t, t.tid, t.counters, t.secrets,
                                 IFNULL(t.lock, -1), IFNULL(t.sequence, -1), t.hid,
                                 e.rowid AS e, e.eid, IIF(rec.data IS NULL, 1, 0) AS deleted,
                                 rec.anchor, e.ctime, rec.mtime, e.store,
                                 rec.summary, rec.tags, rec.data
                              FROM rec
                              INNER JOIN rec_entries e ON (e.eid = rec.eid)
                              INNER JOIN rec_threads t ON (t.tid = e.tid)
                              WHERE 1+1)").len;

        if (!filter.allow_deleted) {
            sql.len += Fmt(sql.TakeAvailable(), " AND rec.data IS NOT NULL").len;
        }
        if (filter.min_thread >= 0) {
            sql.len += Fmt(sql.TakeAvailable(), " AND t.thread >= ?4").len;
        }
        if (filter.min_anchor >= 0) {
            sql.len += Fmt(sql.TakeAvailable(), " AND t.tid IN (SELECT tid FROM rec_entries WHERE e.anchor >= ?5)").len;
        }

        sql.len += Fmt(sql.TakeAvailable(), " ORDER BY t.hid ASC NULLS LAST, t.thread, e.store, rec.idx DESC").len;
    }

    if (!instance->db->Prepare(sql.data, &stmt))
        return false;

    sqlite3_bind_text(stmt, 1, filter.single_tid, -1, SQLITE_STATIC);
    sqlite3_bind_int64(stmt, 2, -userid);
    sqlite3_bind_int64(stmt, 3, filter.audit_anchor);
    sqlite3_bind_int64(stmt, 4, filter.min_thread);
    sqlite3_bind_int64(stmt, 5, filter.min_anchor);
    sqlite3_bind_int(stmt, 6, 0 + filter.read_data);

    read_data = filter.read_data;

    step = true;
    cursor = {};

    return true;
}

bool RecordWalker::Next()
{
    if (!Step())
        return false;

    step = true;
    return true;
}

bool RecordWalker::NextInThread()
{
    int64_t t = cursor.t;

    if (!Step())
        return false;
    if (cursor.t != t)
        return false;

    step = true;
    return true;
}

bool RecordWalker::Step()
{
    if (stmt.IsDone())
        return false;

    if (!step)
        return true;
    step = false;

again:
    if (!stmt.Step())
        return false;

    int64_t t = sqlite3_column_int64(stmt, 0);
    int64_t e = sqlite3_column_int64(stmt, 7);
    int64_t lock = sqlite3_column_int64(stmt, 4);
    int64_t sequence = sqlite3_column_int64(stmt, 5);

    // This can happen with the recursive CTE is used for historical data
    if (e == cursor.e)
        goto again;

    cursor.t = t;
    cursor.tid = (const char *)sqlite3_column_text(stmt, 1);
    cursor.counters = (const char *)sqlite3_column_text(stmt, 2);
    cursor.secrets = (const char *)sqlite3_column_text(stmt, 3);
    cursor.locked = (lock >= 0 && lock <= now);
    cursor.sequence = sequence;
    cursor.hid = (const char *)sqlite3_column_text(stmt, 6);

    cursor.e = e;
    cursor.eid = (const char *)sqlite3_column_text(stmt, 8);
    cursor.deleted = !!sqlite3_column_int(stmt, 9);
    cursor.anchor = sqlite3_column_int64(stmt, 10);
    cursor.ctime = sqlite3_column_int64(stmt, 11);
    cursor.mtime = sqlite3_column_int64(stmt, 12);
    cursor.store = (const char *)sqlite3_column_text(stmt, 13);
    cursor.summary = (const char *)sqlite3_column_text(stmt, 14);
    cursor.tags = MakeSpan((const char *)sqlite3_column_text(stmt, 15), sqlite3_column_bytes(stmt, 15));

    if (read_data) {
        cursor.data = MakeSpan((const char *)sqlite3_column_text(stmt, 16), sqlite3_column_bytes(stmt, 16));
    } else {
        cursor.data = {};
    }

    return true;
}

void HandleRecordList(http_IO *io, InstanceHolder *instance)
{
    const http_RequestInfo &request = io->Request();

    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);
    const SessionStamp *stamp = session ? session->GetStamp(instance) : nullptr;

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!stamp) {
        LogError("User is not allowed to list data");
        io->SendError(403);
        return;
    }

    int64_t anchor = -1;
    bool allow_deleted = false;
    {
        if (const char *str = request.GetQueryValue("anchor"); str) {
            if (!ParseInt(str, &anchor)) {
                io->SendError(422);
                return;
            }
            if (anchor <= 0) {
                LogError("Anchor must be a positive number");
                io->SendError(422);
                return;
            }
        }

        if (const char *str = request.GetQueryValue("deleted"); str && !ParseBool(str, &allow_deleted)) {
            io->SendError(422);
            return;
        }

        if (!stamp->HasPermission(UserPermission::DataRead) ||
                !stamp->HasPermission(UserPermission::DataAudit)) {
            if (anchor >= 0) {
                LogError("User is not allowed to access historical data");
                io->SendError(403);
                return;
            }
            if (allow_deleted) {
                LogError("User is not allowed to access deleted data");
                io->SendError(403);
                return;
            }
        }
    }

    RecordWalker walker;
    {
        RecordFilter filter = {};

        filter.audit_anchor = anchor;
        filter.allow_deleted = allow_deleted;
        filter.use_claims = !stamp->HasPermission(UserPermission::DataRead);

        if (!walker.Prepare(instance, session->userid, filter))
            return;
    }

    http_SendJson(io, 200, [&](json_Writer *json) {
        json->StartArray();

        while (walker.Next()) {
            const RecordInfo *cursor = walker.GetCursor();
            int64_t max_anchor = -1;

            json->StartObject();

            json->Key("tid"); json->String(cursor->tid);
            if (cursor->sequence >= 0) {
                json->Key("sequence"); json->Int64(cursor->sequence);
            } else {
                json->Key("sequence"); json->Null();
            }
            json->Key("hid"); json->StringOrNull(cursor->hid);
            json->Key("saved"); json->Bool(true);
            json->Key("locked"); json->Bool(cursor->locked);

            json->Key("entries"); json->StartArray();
            do {
                json->StartObject();

                json->Key("store"); json->String(cursor->store);
                json->Key("eid"); json->String(cursor->eid);
                if (stamp->HasPermission(UserPermission::DataAudit)) {
                    json->Key("deleted"); json->Bool(cursor->deleted);
                } else {
                    K_ASSERT(!cursor->deleted);
                }
                json->Key("anchor"); json->Int64(cursor->anchor);
                json->Key("saved"); json->Bool(true);
                json->Key("ctime"); json->Int64(cursor->ctime);
                json->Key("mtime"); json->Int64(cursor->mtime);
                if (cursor->summary) {
                    json->Key("summary"); json->String(cursor->summary);
                } else {
                    json->Key("summary"); json->Null();
                }
                if (cursor->tags.ptr) {
                    json->Key("tags"); json->Raw(cursor->tags);
                } else {
                    json->Key("tags"); json->Null();
                }

                max_anchor = std::max(max_anchor, cursor->anchor);

                json->EndObject();
            } while (walker.NextInThread());
            json->EndArray();

            json->Key("anchor"); json->Int64(max_anchor);

            json->EndObject();
        }
        if (!walker.IsValid())
            return;

        json->EndArray();
    });
}

void HandleRecordGet(http_IO *io, InstanceHolder *instance)
{
    const http_RequestInfo &request = io->Request();

    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);
    const SessionStamp *stamp = session ? session->GetStamp(instance) : nullptr;

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!stamp) {
        LogError("User is not allowed to load data");
        io->SendError(403);
        return;
    }

    const char *tid = nullptr;
    int64_t anchor = -1;
    bool allow_deleted = false;
    {
        tid = request.GetQueryValue("tid");
        if (!tid) {
            LogError("Missing 'tid' parameter");
            io->SendError(422);
            return;
        }

        if (const char *str = request.GetQueryValue("anchor"); str) {
            if (!ParseInt(str, &anchor)) {
                io->SendError(422);
                return;
            }
            if (anchor <= 0) {
                LogError("Anchor must be a positive number");
                io->SendError(422);
                return;
            }
        }

        if (const char *str = request.GetQueryValue("deleted"); str && !ParseBool(str, &allow_deleted)) {
            io->SendError(422);
            return;
        }

        if (!stamp->HasPermission(UserPermission::DataRead) ||
                !stamp->HasPermission(UserPermission::DataAudit)) {
            if (anchor >= 0) {
                LogError("User is not allowed to access historical data");
                io->SendError(403);
                return;
            }
            if (allow_deleted) {
                LogError("User is not allowed to access deleted data");
                io->SendError(403);
                return;
            }
        }
    }

    RecordWalker walker;
    {
        RecordFilter filter = {};

        filter.single_tid = tid;
        filter.audit_anchor = anchor;
        filter.allow_deleted = allow_deleted;
        filter.use_claims = !stamp->HasPermission(UserPermission::DataRead);
        filter.read_data = true;

        if (!walker.Prepare(instance, session->userid, filter))
            return;
    }

    if (!walker.Next()) {
        if (walker.IsValid()) {
            LogError("Thread '%1' does not exist", tid);
            io->SendError(404);
        }
        return;
    }

    http_SendJson(io, 200, [&](json_Writer *json) {
        const RecordInfo *cursor = walker.GetCursor();
        int64_t max_anchor = -1;

        json->StartObject();

        json->Key("tid"); json->String(cursor->tid);
        if (cursor->sequence >= 0) {
            json->Key("sequence"); json->Int64(cursor->sequence);
        } else {
            json->Key("sequence"); json->Null();
        }
        json->Key("hid"); json->StringOrNull(cursor->hid);
        json->Key("counters"); json->Raw(cursor->counters);
        json->Key("saved"); json->Bool(true);
        json->Key("locked"); json->Bool(cursor->locked);

        json->Key("entries"); json->StartArray();
        do {
            json->StartObject();

            json->Key("store"); json->String(cursor->store);
            json->Key("eid"); json->String(cursor->eid);
            if (stamp->HasPermission(UserPermission::DataAudit)) {
                json->Key("deleted"); json->Bool(cursor->deleted);
            } else {
                K_ASSERT(!cursor->deleted);
            }
            json->Key("anchor"); json->Int64(cursor->anchor);
            json->Key("saved"); json->Bool(true);
            json->Key("ctime"); json->Int64(cursor->ctime);
            json->Key("mtime"); json->Int64(cursor->mtime);
            if (cursor->summary) {
                json->Key("summary"); json->String(cursor->summary);
            } else {
                json->Key("summary"); json->Null();
            }
            if (cursor->tags.ptr) {
                json->Key("tags"); json->Raw(cursor->tags);
            } else {
                json->Key("tags"); json->Null();
            }
            if (cursor->data.ptr) {
                json->Key("data"); json->Raw(cursor->data);
            } else {
                json->Key("data"); json->Null();
            }

            max_anchor = std::max(max_anchor, cursor->anchor);

            json->EndObject();
        } while (walker.NextInThread());
        json->EndArray();

        if (!walker.IsValid())
            return;

        json->Key("anchor"); json->Int64(max_anchor);

        json->EndObject();
    });
}

void HandleRecordAudit(http_IO *io, InstanceHolder *instance)
{
    const http_RequestInfo &request = io->Request();

    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!session->HasPermission(instance, UserPermission::DataAudit)) {
        LogError("User is not allowed to audit data");
        io->SendError(403);
        return;
    }

    const char *tid = request.GetQueryValue("tid");
    if (!tid) {
        LogError("Missing 'tid' parameter");
        io->SendError(422);
        return;
    }

    sq_Statement stmt;
    if (!instance->db->Prepare(R"(SELECT f.anchor, f.eid, e.store, IIF(f.data IS NOT NULL, 'save', 'delete') AS type,
                                         f.userid, f.username
                                  FROM rec_threads t
                                  INNER JOIN rec_fragments f ON (f.tid = t.tid)
                                  INNER JOIN rec_entries e ON (e.eid = f.eid)
                                  WHERE t.tid = ?1
                                  ORDER BY f.anchor)", &stmt, tid))
        return;

    if (!stmt.Step()) {
        if (stmt.IsValid()) {
            LogError("Thread '%1' does not exist", tid);
            io->SendError(404);
        }
        return;
    }

    http_SendJson(io, 200, [&](json_Writer *json) {
        json->StartArray();

        do {
            json->StartObject();

            json->Key("anchor"); json->Int64(sqlite3_column_int64(stmt, 0));
            json->Key("eid"); json->String((const char *)sqlite3_column_text(stmt, 1));
            json->Key("store"); json->String((const char *)sqlite3_column_text(stmt, 2));
            json->Key("type"); json->String((const char *)sqlite3_column_text(stmt, 3));
            json->Key("userid"); json->Int64(sqlite3_column_int64(stmt, 4));
            json->Key("username"); json->String((const char *)sqlite3_column_text(stmt, 5));

            json->EndObject();
        } while (stmt.Step());
        if (!stmt.IsValid())
            return;

        json->EndArray();
    });
}

static const char *MakeExportFileName(const char *instance_key, int64_t export_id, int64_t ctime, Allocator *alloc)
{
    TimeSpec spec = DecomposeTimeUTC(ctime);
    Span<char> basename = Fmt(alloc, "%1_%2_%3.json.gz", instance_key, export_id, FmtTimeIso(spec));

    for (char &c: basename) {
        c = (c == '/') ? '@' : c;
    }

    const char *filename = Fmt(alloc, "%1%/%2", gp_config.export_directory, basename).ptr;
    return filename;
}

int64_t ExportRecords(InstanceHolder *instance, int64_t userid, const ExportSettings &settings, ExportInfo *out_info)
{
    BlockAllocator temp_alloc;

    int fd = -1;
    const char *tmp_filename = CreateUniqueFile(gp_config.export_directory, nullptr, ".tmp", &temp_alloc, &fd);
    if (!tmp_filename)
        return -1;
    K_DEFER {
        CloseDescriptor(fd);
        UnlinkFile(tmp_filename);
    };

    RecordWalker walker;
    {
        RecordFilter filter = {};

        filter.min_thread = settings.thread;
        filter.min_anchor = settings.anchor;
        filter.read_data = true;

        if (!walker.Prepare(instance, 0, filter))
            return -1;
    }

    const RecordInfo *cursor = walker.GetCursor();

    StreamWriter st(fd, tmp_filename, WriteBufferMode::Block, 0, CompressionType::Gzip);
    json_Writer json(&st);

    int64_t now = GetUnixTime();
    int64_t max_thread = -1;
    int64_t max_anchor = -1;
    int64_t threads = 0;

    json.StartObject();

    json.Key("format"); json.Int(1);

    json.Key("threads"); json.StartArray();
    while (walker.Next()) {
        json.StartObject();

        json.Key("tid"); json.String(cursor->tid);
        if (cursor->sequence >= 0) {
            json.Key("sequence"); json.Int64(cursor->sequence);
        } else {
            json.Key("sequence"); json.Null();
        }
        json.Key("hid"); json.StringOrNull(cursor->hid);
        json.Key("counters"); json.Raw(cursor->counters);
        json.Key("secrets"); json.Raw(cursor->secrets);

        json.Key("entries"); json.StartObject();
        do {
            json.Key(cursor->store); json.StartObject();

            json.Key("store"); json.String(cursor->store);
            json.Key("eid"); json.String(cursor->eid);
            json.Key("anchor"); json.Int64(cursor->anchor);
            json.Key("ctime"); json.Int64(cursor->ctime);
            json.Key("mtime"); json.Int64(cursor->mtime);
            if (cursor->tags.ptr) {
                json.Key("tags"); json.Raw(cursor->tags);
            } else {
                json.Key("tags"); json.Null();
            }
            if (cursor->data.ptr) {
                json.Key("data"); json.Raw(cursor->data);
            } else {
                json.Key("data"); json.Null();
            }

            json.EndObject();

            max_thread = std::max(max_thread, cursor->t);
            max_anchor = std::max(max_anchor, cursor->anchor);
        } while (walker.NextInThread());
        json.EndObject();

        json.EndObject();

        threads++;
    }
    if (!walker.IsValid())
        return -1;
    json.EndArray();

    json.EndObject();

    if (!st.Close())
        return -1;

    if (!threads) {
        sq_Statement stmt;
        if (!instance->db->Prepare(R"(SELECT thread, anchor
                                      FROM rec_exports
                                      ORDER BY export DESC)", &stmt))
            return -1;

        if (stmt.Step()) {
            max_thread = sqlite3_column_int64(stmt, 0);
            max_anchor = sqlite3_column_int64(stmt, 1);
        } else if (stmt.IsValid()) {
            max_thread = 0;
            max_anchor = 0;
        } else {
            return -1;
        }
    }

    int64_t export_id;
    char secret[33];

    static_assert(K_SIZE(secret) == K_SIZE(ExportInfo::secret));
    Fmt(secret, "%1", FmtRandom(32));

    bool success = instance->db->Transaction([&]() {
        // Create export metadata
        {
            sq_Statement stmt;
            if (!instance->db->Prepare(R"(INSERT INTO rec_exports (ctime, userid, thread, anchor, threads, scheduled, secret)
                                          VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)
                                          RETURNING export)",
                                       &stmt, now, userid, max_thread, max_anchor, threads, 0 + settings.scheduled, secret))
                return false;
            if (!stmt.GetSingleValue(&export_id))
                return false;
        }

        const char *filename = MakeExportFileName(instance->key.ptr, export_id, now, &temp_alloc);

        if (threads && RenameFile(tmp_filename, filename, 0) != RenameResult::Success)
            return false;

        return true;
    });
    if (!success)
        return -1;

    if (out_info) {
        out_info->max_thread = max_thread;
        out_info->max_anchor = max_anchor;
        CopyString(secret, out_info->secret);
    }

    return export_id;
}

void HandleBulkExport(http_IO *io, InstanceHolder *instance)
{
    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    int64_t userid;
    {
        const auto check = [](uint32_t permissions) { return permissions & (int)UserPermission::BulkExport; };

        userid = CheckApiPermission(io, instance, check);
        if (userid < 0)
            return;
    }

    ExportSettings settings;
    {
        bool success = http_ParseJson(io, Kibibytes(1), [&](json_Parser *json) {
            bool valid = true;

            for (json->ParseObject(); json->InObject(); ) {
                Span<const char> key = json->ParseKey();

                if (key == "thread") {
                    json->SkipNull() || json->ParseInt(&settings.thread);
                } else if (key == "anchor") {
                    json->SkipNull() || json->ParseInt(&settings.anchor);
                } else {
                    json->UnexpectedKey(key);
                    valid = false;
                }
            }
            valid &= json->IsValid();

            return valid;
        });

        if (!success) {
            io->SendError(422);
            return;
        }
    }

    ExportInfo info;
    int64_t export_id = ExportRecords(instance, userid, settings, &info);
    if (export_id < 0)
        return;

    const char *response = Fmt(io->Allocator(), "{ \"export\": %1, \"secret\": \"%2\" }", export_id, info.secret).ptr;
    io->SendText(200, response, "application/json");
}

void HandleBulkList(http_IO *io, InstanceHolder *instance)
{
    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    // Check permissions
    {
        const auto check = [](uint32_t permissions) { return permissions & ((int)UserPermission::BulkExport | (int)UserPermission::BulkDownload); };

        if (CheckApiPermission(io, instance, check) < 0)
            return;
    }

    sq_Statement stmt;
    if (!instance->db->Prepare(R"(SELECT export, ctime, userid, thread,
                                         anchor, threads, scheduled
                                  FROM rec_exports
                                  ORDER BY export)", &stmt))
        return;

    http_SendJson(io, 200, [&](json_Writer *json) {
        json->StartArray();

        while (stmt.Step()) {
            int64_t export_id = sqlite3_column_int64(stmt, 0);
            int64_t ctime = sqlite3_column_int64(stmt, 1);
            int64_t userid = sqlite3_column_int64(stmt, 2);
            int64_t thread = sqlite3_column_int64(stmt, 3);
            int64_t anchor = sqlite3_column_int64(stmt, 4);
            int64_t threads = sqlite3_column_int64(stmt, 5);
            bool scheduled = sqlite3_column_int(stmt, 6);

            json->StartObject();
            json->Key("export"); json->Int64(export_id);
            json->Key("ctime"); json->Int64(ctime);
            json->Key("userid"); json->Int64(userid);
            json->Key("thread"); json->Int64(thread);
            json->Key("anchor"); json->Int64(anchor);
            json->Key("threads"); json->Int64(threads);
            json->Key("scheduled"); json->Bool(scheduled);
            json->EndObject();
        }
        if (!stmt.IsValid())
            return;

        json->EndArray();
    });
}

void HandleBulkDownload(http_IO *io, InstanceHolder *instance)
{
    const http_RequestInfo &request = io->Request();

    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    int64_t export_id;
    if (const char *str = request.GetQueryValue("export"); str) {
        if (!ParseInt(str, &export_id)) {
            io->SendError(422);
            return;
        }
        if (export_id <= 0) {
            LogError("Export ID must be a positive number");
            io->SendError(422);
            return;
        }
    } else {
        LogError("Missing 'export' parameter");
        io->SendError(422);
        return;
    }

    // The secret value allows users without export but without fetch permission to download the export after it's made
    const char *secret = request.GetHeaderValue("X-Export-Secret");

    if (!secret) {
        const auto check = [](uint32_t permissions) { return permissions & (int)UserPermission::BulkDownload; };

        if (CheckApiPermission(io, instance, check) < 0)
            return;
    }

    int64_t ctime;
    int64_t threads;
    {
        sq_Statement stmt;
        if (!instance->db->Prepare(R"(SELECT ctime, threads FROM rec_exports
                                      WHERE export = ?1 AND secret = IFNULL(?2, secret))",
                                   &stmt, export_id, secret))
            return;

        if (!stmt.Step()) {
            if (stmt.IsValid()) {
                LogError("Unknown export %1", export_id);
                io->SendError(404);
            }
            return;
        }

        ctime = sqlite3_column_int64(stmt, 0);
        threads = sqlite3_column_int64(stmt, 1);
    }

    if (!threads) {
        LogError("Cannot download empty export");
        io->SendError(404);
        return;
    }

    TimeSpec spec = DecomposeTimeLocal(ctime);
    Span<const char> name = Fmt(io->Allocator(), "%1_%2_%3", instance->key, export_id, FmtTimeIso(spec));
    const char *filename = MakeExportFileName(instance->key.ptr, export_id, ctime, io->Allocator());

    io->AddHeader("Content-Encoding", "gzip");
    io->AddHeader("X-Export-Name", name);
    io->SendFile(200, filename);
}

static void Encode30Bits(uint32_t value, char *out_buf)
{
    static const char characters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

    out_buf[0] = characters[(value >> 25) & 0x1F];
    out_buf[1] = characters[(value >> 20) & 0x1F];
    out_buf[2] = characters[(value >> 15) & 0x1F];
    out_buf[3] = characters[(value >> 10) & 0x1F];
    out_buf[4] = characters[(value >> 5) & 0x1F];
    out_buf[5] = characters[value & 0x1F];
}

static void GenerateULID(int64_t time, char out_ulid[27])
{
    Encode30Bits(time & 0x100000, out_ulid + 4);
    Encode30Bits(time >> 20, out_ulid + 0);

    uint32_t rnd[3];
    FillRandomSafe(rnd, K_SIZE(rnd));

    Encode30Bits(rnd[0], out_ulid + 10);
    Encode30Bits(rnd[1], out_ulid + 16);
    Encode30Bits(rnd[2], out_ulid + 20);
}

void HandleBulkImport(http_IO *io, InstanceHolder *instance)
{
    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    int64_t userid;
    const char *username;
    {
        const auto check = [](uint32_t permissions) { return permissions & (int)UserPermission::BulkImport; };

        userid = CheckApiPermission(io, instance, check, &username);
        if (userid < 0)
            return;
    }

    HeapArray<ImportData> imports;
    {
        bool success = http_ParseJson(io, Mebibytes(8), [&](json_Parser *json) {
            bool valid = true;

            for (json->ParseArray(); json->InArray(); ) {
                ImportData *import = imports.AppendDefault();

                for (json->ParseObject(); json->InObject(); ) {
                    Span<const char> key = json->ParseKey();

                    if (key == "fid") {
                        json->ParseString(&import->fid);
                    } else if (key == "draft") {
                        json->ParseBool(&import->draft);
                    } else if (key == "entries") {
                        for (json->ParseObject(); json->InObject(); ) {
                            ImportEntry entry = {};

                            entry.store = json->ParseKey().ptr;
                            json->SkipNull() || json->PassThrough(&entry.data);

                            import->entries.Append(entry);
                        }
                    } else {
                        json->UnexpectedKey(key);
                        valid = false;
                    }
                }
            }
            valid &= json->IsValid();

            if (valid) {
                for (const ImportData &import: imports) {
                    for (const ImportEntry &entry: import.entries) {
                        if (entry.data.len && !StartsWith(entry.data, "{")) {
                            LogError("Expected null or object for entry data");
                            valid = false;
                        }
                    }
                }
            }

            return valid;
        });

        if (!success) {
            io->SendError(422);
            return;
        }
    }

    // Expand entry data with annotations
    {
        Async async;

        for (ImportData &import: imports) {
            for (Size i = 0; i < import.entries.len; i++) {
                ImportEntry *entry = &import.entries[i];

                if (entry->data.len) {
                    async.Run([=] {
                        Span<const char> data = ExpandData(entry->data, io->Allocator());

                        if (!data.len)
                            return false;

                        entry->data = data;
                        return true;
                    });
                }
            }
        }

        if (!async.Sync())
            return;
    }

    bool success = instance->db->Transaction([&]() {
        int64_t now = GetUnixTime();
        int64_t fs = instance->fs_version.load();

        for (const ImportData &import: imports) {
            char tid[64];
            bool has_sequence;

            if (import.fid) {
                sq_Statement stmt;
                if (!instance->db->Prepare("SELECT tid, sequence FROM rec_threads WHERE fid = ?1", &stmt, import.fid))
                    return false;

                if (stmt.Step()) {
                    const char *ulid = (const char *)sqlite3_column_text(stmt, 0);
                    CopyString(ulid, tid);

                    has_sequence = (sqlite3_column_type(stmt, 1) != SQLITE_NULL);
                } else if (stmt.IsValid()) {
                    GenerateULID(now, tid);
                    has_sequence = false;
                } else {
                    return false;
                }
            } else {
                GenerateULID(now, tid);
                has_sequence = false;
            }

            int64_t sequence = -1;

            // Get unique sequence value
            if (!has_sequence && !import.draft) {
                sq_Statement stmt;
                if (!instance->db->Prepare(R"(UPDATE seq_counters SET state = state + 1
                                              WHERE key = '@sequence'
                                              RETURNING state)", &stmt))
                    return false;
                if (!stmt.GetSingleValue(&sequence))
                    return false;
            }

            // Create or update relevant thread
            if (!instance->db->Run(R"(INSERT INTO rec_threads (tid, counters, secrets, sequence, hid, fid)
                                      VALUES (?1, '{}', '{}', ?2, ?2, ?3)
                                      ON CONFLICT (tid) DO UPDATE SET sequence = IFNULL(excluded.sequence, sequence),
                                                                      hid = IFNULL(excluded.hid, hid))",
                                   tid, sequence >= 0 ? sq_Binding(sequence) : sq_Binding(), import.fid))
                return false;

            for (const ImportEntry &entry: import.entries) {
                char eid[64];
                int64_t prev_anchor = -1;
                int64_t new_anchor = -1;

                // Get existing EID and anchor (if any)
                {
                    sq_Statement stmt;
                    if (!instance->db->Prepare("SELECT eid, anchor FROM rec_entries WHERE tid = ?1 AND store = ?2",
                                               &stmt, tid, entry.store))
                        return false;

                    if (stmt.Step()) {
                        const char *ulid = (const char *)sqlite3_column_text(stmt, 0);
                        CopyString(ulid, eid);

                        prev_anchor = sqlite3_column_int64(stmt, 1);
                    } else if (stmt.IsValid()) {
                        GenerateULID(now, eid);
                        prev_anchor = -1;
                    } else {
                        return false;
                    }
                }

                const char *tags = import.draft ? "['draft']" : "[]";

                // Insert entry fragment
                {
                    sq_Statement stmt;
                    if (!instance->db->Prepare(R"(INSERT INTO rec_fragments (previous, tid, eid, userid, username,
                                                                             mtime, fs, hid, data, tags)
                                                  VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10)
                                                  RETURNING anchor)",
                                               &stmt, prev_anchor > 0 ? sq_Binding(prev_anchor) : sq_Binding(), tid,
                                               eid, userid, username, now, fs,
                                               sequence >= 0 ? sq_Binding(sequence) : sq_Binding(), entry.data, tags))
                        return false;
                    if (!stmt.GetSingleValue(&new_anchor))
                        return false;
                }

                // Create or update store entry
                if (prev_anchor < 0) {
                    if (!instance->db->Run(R"(INSERT INTO rec_entries (tid, eid, anchor, ctime, mtime,
                                                                       store, deleted, data, tags)
                                              VALUES (?1, ?2, ?3, ?4, ?4, ?5, ?6, ?7, ?8))",
                                           tid, eid, new_anchor, now, entry.store, 0 + !entry.data.len, entry.data, tags))
                        return false;
                } else {
                    if (!instance->db->Run(R"(UPDATE rec_entries SET anchor = ?2,
                                                                     mtime = ?3,
                                                                     deleted = ?4,
                                                                     summary = NULL,
                                                                     data = json_patch(IFNULL(data, json_object()), ?5),
                                                                     tags = ?6
                                              WHERE eid = ?1)",
                                           eid, new_anchor, now, 0 + !entry.data.len, entry.data, tags))
                        return false;
                }
            }
        }

        instance->reserve_rnd = GetRandomInt64(0, 0xFFFFFFFFFFFF);

        return true;
    });
    if (!success)
        return;

    io->SendText(200, "{}", "application/json");
}

static const char *TagsToJson(Span<const char *const> tags, Allocator *alloc)
{
    HeapArray<char> buf(alloc);

    if (!tags.len)
        return "[]";

    Fmt(&buf, "[");
    for (const char *tag: tags) {
        K_ASSERT(CheckTag(tag));
        Fmt(&buf, "\"%1\", ", tag);
    }
    buf.len -= 2;
    Fmt(&buf, "]");

    return buf.Leak().ptr;
}

static int64_t RunCounter(const CounterInfo &counter, int64_t state, int64_t reservation, int64_t *out_state)
{
    if (counter.max) {
        K_ASSERT(counter.max >= 1 && counter.max <= 64);

        uint64_t mask = state ? (uint64_t)state : ((1u << counter.max) - 1);

        if (counter.randomize) {
            int range = PopCount(mask);

            FastRandom rng((uint64_t)reservation);
            int rnd = rng.GetInt(0, range);
            int value = -1;

            while (rnd >= 0) {
                value++;
                rnd -= !!(mask & (1u << value));
            };

            *out_state = (int64_t)(mask & ~(1u << value));
            return value + 1;
        } else {
            int64_t value = CountTrailingZeros(mask);

            *out_state = (int64_t)(mask & ~(1u << value));
            return value + 1;
        }
    } else {
        int64_t value = (int64_t)state + 1;

        *out_state = value;
        return value;
    }
}

static bool PrepareSignup(const InstanceHolder *instance, const char *username,
                          SignupInfo &info, Allocator *alloc, smtp_MailContent *out_mail)
{
    Span<char> token;
    {
        Span<const char> msg = Fmt(alloc, R"({"key": "%1"})", username);

        Span<uint8_t> cypher = AllocateSpan<uint8_t>(alloc, msg.len + crypto_box_SEALBYTES);

        // Encode token
        if (crypto_box_seal((uint8_t *)cypher.ptr, (const uint8_t *)msg.ptr, msg.len, instance->settings.token_pkey) != 0) {
            LogError("Failed to seal token");
            return false;
        }

        // Encode Base64
        token = AllocateSpan<char>(alloc, cypher.len * 2 + 1);
        sodium_bin2hex(token.ptr, (size_t)token.len, cypher.ptr, (size_t)cypher.len);
        token.len = (Size)strlen(token.ptr);
    }

    const char *url = Fmt(alloc, "%1?token=%2", info.url, token).ptr;

    Span<const uint8_t> text = PatchFile(info.text.As<const uint8_t>(), alloc,
                                         [&](Span<const char> expr, StreamWriter *writer) {
        Span<const char> key = TrimStr(expr);

        if (key == "LINK") {
            writer->Write(url);
        } else {
            Print(writer, "{{%1}}", expr);
        }
    });
    Span<const uint8_t> html = PatchFile(info.html.As<const uint8_t>(), alloc,
                                         [&](Span<const char> expr, StreamWriter *writer) {
        Span<const char> key = TrimStr(expr);

        if (key == "LINK") {
            writer->Write(url);
        } else {
            Print(writer, "{{%1}}", expr);
        }
    });

    out_mail->subject = DuplicateString(info.subject, alloc).ptr;
    out_mail->text = (const char *)text.ptr;
    out_mail->html = (const char *)html.ptr;

    return true;
}

void HandleRecordReserve(http_IO *io, InstanceHolder *instance)
{
    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);
    const SessionStamp *stamp = session ? session->GetStamp(instance) : nullptr;

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!stamp || !stamp->HasPermission(UserPermission::DataSave)) {
        LogError("User is not allowed to save data");
        io->SendError(403);
        return;
    }

    HeapArray<CounterInfo> counters;
    {
        bool success = http_ParseJson(io, Kibibytes(4), [&](json_Parser *json) {
            bool valid = true;

            for (json->ParseObject(); json->InObject(); ) {
                Span<const char> key = json->ParseKey();

                if (key == "counters") {
                    for (json->ParseObject(); json->InObject(); ) {
                        CounterInfo counter = {};

                        json->ParseKey(&counter.key);
                        for (json->ParseObject(); json->InObject(); ) {
                            Span<const char> key = json->ParseKey();

                            if (key == "key") {
                                json->ParseString(&counter.key);
                            } else if (key == "max") {
                                json->SkipNull() || json->ParseInt(&counter.max);
                            } else if (key == "randomize") {
                                json->ParseBool(&counter.randomize);
                            } else if (key == "secret") {
                                json->ParseBool(&counter.secret);
                            } else {
                                json->UnexpectedKey(key);
                                valid = false;
                            }
                        }

                        counters.Append(counter);
                    }
                } else {
                    json->UnexpectedKey(key);
                    valid = false;
                }
            }
            valid &= json->IsValid();

            if (valid) {
                for (const CounterInfo &counter: counters) {
                    valid &= CheckKey(counter.key);

                    if (counter.max < 0 || counter.max > 64) {
                        LogError("Counter maximum must be between 1 and 64");
                        valid = false;
                    }
                }
            }

            return valid;
        });

        if (!success) {
            io->SendError(422);
            return;
        }
    }

    int64_t reservation = -1;
    int64_t sequence = -1;
    HeapArray<CounterResult> results;

    bool success = instance->db->Transaction([&]() {
        reservation = instance->reserve_rnd.load();

        // Get current sequence
        {
            sq_Statement stmt;
            if (!instance->db->Prepare("SELECT state FROM seq_counters WHERE key = '@sequence'", &stmt))
                return false;

            if (stmt.Step()) {
                sequence = sqlite3_column_int64(stmt, 0) + 1;
            } else if (stmt.IsValid()) {
                sequence = 1;
            } else {
                return false;
            }
        }

        for (CounterInfo &counter: counters) {
            CounterResult result = {};

            int64_t state;
            {
                sq_Statement stmt;
                if (!instance->db->Prepare("SELECT state FROM seq_counters WHERE key = ?1", &stmt, counter.key))
                    return false;

                if (stmt.Step()) {
                    state = sqlite3_column_int64(stmt, 0);
                } else if (stmt.IsValid()) {
                    state = 0;
                } else {
                    return false;
                }
            }

            result.key = counter.key;
            result.value = RunCounter(counter, state, reservation, &state);

            results.Append(result);
        }

        return true;
    });
    if (!success)
        return;

    http_SendJson(io, 200, [&](json_Writer *json) {
        json->StartObject();

        json->Key("reservation"); json->Int64(reservation);
        json->Key("sequence"); json->Int64(sequence);
        json->Key("counters"); json->StartObject();
        for (const CounterResult &result: results) {
            json->Key(result.key); json->Int(result.value);
        }
        json->EndObject();

        json->EndObject();
    });
}

void HandleRecordSave(http_IO *io, InstanceHolder *instance)
{
    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);
    const SessionStamp *stamp = session ? session->GetStamp(instance) : nullptr;

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!stamp || !stamp->HasPermission(UserPermission::DataSave)) {
        LogError("User is not allowed to save data");
        io->SendError(403);
        return;
    }

    int64_t reservation = -1;
    const char *tid = nullptr;
    FragmentInfo fragment = {};
    HeapArray<DataConstraint> constraints;
    HeapArray<CounterInfo> counters;
    HeapArray<const char *> publics;
    SignupInfo signup = {};
    HeapArray<ScheduleInfo> schedules;
    HeapArray<BlobInfo> blobs;
    int lock = -1;
    bool claim = true;
    {
        bool success = http_ParseJson(io, Mebibytes(8), [&](json_Parser *json) {
            bool valid = true;

            for (json->ParseObject(); json->InObject(); ) {
                Span<const char> key = json->ParseKey();

                if (key == "reservation") {
                    json->SkipNull() || json->ParseInt(&reservation);
                } else if (key == "tid") {
                    json->ParseString(&tid);
                } else if (key == "eid") {
                    json->ParseString(&fragment.eid);
                } else if (key == "store") {
                    json->ParseString(&fragment.store);
                } else if (key == "anchor") {
                    json->SkipNull() || json->ParseInt(&fragment.anchor);
                } else if (key == "fs") {
                    json->ParseInt(&fragment.fs);
                } else if (key == "hid") {
                    json->SkipNull() || json->ParseString(&fragment.hid);
                } else if (key == "summary") {
                    json->SkipNull() || json->ParseString(&fragment.summary);
                } else if (key == "data") {
                    switch (json->PeekToken()) {
                        case json_TokenType::Null: {
                            json->ParseNull();

                            fragment.data = {};
                            fragment.has_data = true;
                        } break;
                        case json_TokenType::StartObject: {
                            json->PassThrough(&fragment.data);
                            fragment.has_data = true;
                        } break;

                        default: {
                            LogError("Unexpected value type for fragment data");
                            valid = false;
                        } break;
                    }
                } else if (key == "tags") {
                    for (json->ParseArray(); json->InArray(); ) {
                        const char *tag = json->ParseString().ptr;
                        fragment.tags.Append(tag);
                    }
                } else if (key == "constraints") {
                    for (json->ParseObject(); json->InObject(); ) {
                        DataConstraint constraint = {};

                        json->ParseKey(&constraint.key);
                        for (json->ParseObject(); json->InObject(); ) {
                            Span<const char> type = json->ParseKey();

                            if (type == "exists") {
                                json->ParseBool(&constraint.exists);
                            } else if (type == "unique") {
                                json->ParseBool(&constraint.unique);
                            } else {
                                json->UnexpectedKey(key);
                                valid = false;
                            }
                        }

                        constraints.Append(constraint);
                    }
                } else if (key == "counters") {
                    for (json->ParseObject(); json->InObject(); ) {
                        CounterInfo counter = {};

                        json->ParseKey(&counter.key);
                        for (json->ParseObject(); json->InObject(); ) {
                            Span<const char> key = json->ParseKey();

                            if (key == "key") {
                                json->ParseString(&counter.key);
                            } else if (key == "max") {
                                json->SkipNull() || json->ParseInt(&counter.max);
                            } else if (key == "randomize") {
                                json->ParseBool(&counter.randomize);
                            } else if (key == "secret") {
                                json->ParseBool(&counter.secret);
                            } else {
                                json->UnexpectedKey(key);
                                valid = false;
                            }
                        }

                        counters.Append(counter);
                    }
                } else if (key == "publics") {
                    for (json->ParseArray(); json->InArray(); ) {
                        const char *key = json->ParseString().ptr;
                        publics.Append(key);
                    }
                } else if (key == "signup") {
                    if (!json->SkipNull()) {
                        signup.enable = true;

                        for (json->ParseObject(); json->InObject(); ) {
                            Span<const char> key = json->ParseKey();

                            if (key == "url") {
                                json->ParseString(&signup.url);
                            } else if (key == "to") {
                                json->ParseString(&signup.to);
                            } else if (key == "subject") {
                                json->ParseString(&signup.subject);
                            } else if (key == "html") {
                                json->ParseString(&signup.html);
                            } else if (key == "text") {
                                json->ParseString(&signup.text);
                            } else {
                                json->UnexpectedKey(key);
                                valid = false;
                            }
                        }
                    }
                } else if (key == "schedules") {
                    if (!json->SkipNull()) {
                        for (json->ParseObject(); json->InObject(); ) {
                            ScheduleInfo schedule = {};

                            json->ParseKey(&schedule.store);

                            for (json->ParseObject(); json->InObject(); ) {
                                Span<const char> key = json->ParseKey();

                                if (key == "date") {
                                    json->SkipNull() || json->ParseString(&schedule.date);
                                } else if (key == "period") {
                                    json->SkipNull() || json->ParseInt(&schedule.period);
                                } else if (key == "count") {
                                    json->SkipNull() || json->ParseInt(&schedule.count);
                                } else if (key == "url") {
                                    json->ParseString(&schedule.url);
                                } else if (key == "to") {
                                    json->SkipNull() || json->ParseString(&schedule.to);
                                } else if (key == "subject") {
                                    json->SkipNull() || json->ParseString(&schedule.subject);
                                } else if (key == "html") {
                                    json->SkipNull() || json->ParseString(&schedule.html);
                                } else if (key == "text") {
                                    json->SkipNull() || json->ParseString(&schedule.text);
                                } else {
                                    json->UnexpectedKey(key);
                                    valid = false;
                                }
                            }

                            schedules.Append(schedule);
                        }
                    }
                } else if (key == "blobs") {
                    for (json->ParseArray(); json->InArray(); ) {
                        BlobInfo blob = {};

                        for (json->ParseObject(); json->InObject(); ) {
                            Span<const char> key = json->ParseKey();

                            if (key == "sha256") {
                                json->ParseString(&blob.sha256);
                            } else if (key == "name") {
                                json->ParseString(&blob.name);
                            } else {
                                json->UnexpectedKey(key);
                                valid = false;
                            }
                        }

                        blobs.Append(blob);
                    }
                } else if (key == "lock") {
                    switch (json->PeekToken()) {
                        case json_TokenType::Null: {
                            json->ParseNull();
                            lock = -1;
                        } break;
                        case json_TokenType::Bool: {
                            bool value;
                            json->ParseBool(&value);

                            lock = value ? 0 : -1;
                        } break;
                        case json_TokenType::Number: { json->ParseInt(&lock); } break;

                        default: {
                            LogError("Unexpected value type for lock");
                            valid = false;
                        } break;
                    }
                } else if (key == "claim") {
                    json->ParseBool(&claim);
                } else {
                    json->UnexpectedKey(key);
                    valid = false;
                }
            }
            valid &= json->IsValid();

            if (valid) {
                valid &= CheckULID(tid);

                if (fragment.fs < 0 || !CheckULID(fragment.eid) || !fragment.store || !fragment.has_data) {
                    LogError("Missing or invalid fragment fields");
                    valid = false;
                }
                for (const char *tag: fragment.tags) {
                    valid &= CheckTag(tag);
                }

                for (const DataConstraint &constraint: constraints) {
                    valid &= CheckKey(constraint.key);
                }

                if (counters.len && reservation < 0) {
                    LogError("Cannot use counters without reservation");
                    valid = false;
                }
                for (const CounterInfo &counter: counters) {
                    valid &= CheckKey(counter.key);

                    if (counter.max < 0 || counter.max > 64) {
                        LogError("Counter maximum must be between 1 and 64");
                        valid = false;
                    }
                }

                for (const char *key: publics) {
                    valid &= CheckKey(key);
                }

                if (signup.enable) {
                    bool content = signup.text.len || signup.html.len;

                    if (!signup.url || !IsMailValid(signup.to) || !signup.subject || !content) {
                        LogError("Missing or invalid signup fields");
                        valid = false;
                    }
                }
                for (const ScheduleInfo &schedule: schedules) {
                    if (!schedule.store || !schedule.url) {
                        LogError("Missing or invalid schedule fields");
                        valid = false;
                    }
                    if (schedule.date) {
                        valid &= CheckDate(schedule.date);
                    }
                    if (schedule.period < 0 || schedule.count < 0) {
                        LogError("Invalid schedule period or count");
                        valid = false;
                    }
                    if (schedule.to) {
                        bool content = schedule.text.len || schedule.html.len;

                        if (!IsMailValid(schedule.to) || !schedule.subject || !content) {
                            LogError("Invalid schedule mail");
                            valid = false;
                        }
                    }
                }

                for (const BlobInfo &blob: blobs) {
                    valid &= CheckSha256(blob.sha256);

                    if (!blob.name || !blob.name[0] || PathIsAbsolute(blob.name) || PathContainsDotDot(blob.name)) {
                        LogError("Invalid blob filename");
                        valid = false;
                    }
                }
            }

            return valid;
        });

        if (!success) {
            io->SendError(422);
            return;
        }
    }

    // Safety checks
    if (signup.enable && session->userid < 0) {
        LogError("Cannot sign up from this session");
        io->SendError(403);
        return;
    }
    if (schedules.len && !session->HasPermission(instance, UserPermission::MessageMail)) {
        LogError("Cannot set up schedules from this session");
        io->SendError(403);
        return;
    }

    // Create full session for guests
    if (!session->userid) {
        const char *username = signup.enable ? signup.to : nullptr;

        session = MigrateGuestSession(io, instance, username);
        if (!session)
            return;

        stamp = session->GetStamp(instance);
        if (!stamp)
            return;

        K_ASSERT(session->userid < 0);
    }

    bool signup_send = false;
    smtp_MailContent signup_mail;

    // Send signup mails from upgraded guest session
    if (signup.enable && session->userid < 0) {
        if (!PrepareSignup(instance, session->username, signup, io->Allocator(), &signup_mail))
            return;
        signup_send = true;
    }

    int64_t new_anchor = -1;

    bool success = instance->db->Transaction([&]() {
        int64_t now = GetUnixTime();

        // Make sure there's no conflict!
        {
            int64_t rnd = GetRandomInt64(0, 0xFFFFFFFFFFFF);
            int64_t reserved = instance->reserve_rnd.exchange(rnd);

            if (reservation >= 0) {
                if (reservation != reserved) {
                    LogError("Reservation conflicts, please retry");
                    io->SendError(412);
                    return false;
                }

                reservation = reserved;
            }
        }

        // Check for existing thread and claim
        bool new_thread;
        bool has_sequence;
        bool claimed;
        {
            sq_Statement stmt;
            if (!instance->db->Prepare(R"(SELECT IFNULL(t.lock, -1) AS lock,
                                                 IIF(t.sequence IS NOT NULL, 1, 0) AS sequenced,
                                                 IIF(c.userid IS NOT NULL, 1, 0) AS claimed
                                          FROM rec_threads t
                                          LEFT JOIN ins_claims c ON (c.tid = t.tid AND c.userid = ?2)
                                          WHERE t.tid = ?1)",
                                       &stmt, tid, -session->userid))
                return false;

            if (stmt.Step()) {
                int64_t lock = sqlite3_column_int64(stmt, 0);

                if (lock >= 0 && lock <= now) {
                    LogError("This record is locked");
                    io->SendError(403);
                    return false;
                }

                new_thread = false;
                has_sequence = sqlite3_column_int(stmt, 1);
                claimed = sqlite3_column_int(stmt, 2);
            } else if (stmt.IsValid()) {
                new_thread = true;
                has_sequence = false;
                claimed = false;
            } else {
                return false;
            }
        }

        // Check for single TID mode
        if (stamp->single && !claimed) {
            sq_Statement stmt;
            if (!instance->db->Prepare("SELECT rowid FROM ins_claims WHERE userid = ?1",
                                       &stmt, -session->userid))
                return false;

            if (stmt.Step()) {
                if (signup.enable) {
                    LogError("Cannot create new registration");
                } else {
                    LogError("Cannot create new thread");
                }
                io->SendError(403);
                return false;
            } else if (!stmt.IsValid()) {
                return false;
            }
        }

        // Check for existing entry and check for lock or mismatch
        int64_t prev_anchor;
        {
            sq_Statement stmt;
            if (!instance->db->Prepare("SELECT tid, store, anchor FROM rec_entries e WHERE e.eid = ?1",
                                       &stmt, fragment.eid))
                return false;

            if (stmt.Step()) {
                const char *prev_tid = (const char *)sqlite3_column_text(stmt, 0);
                const char *prev_store = (const char *)sqlite3_column_text(stmt, 1);

                if (prev_tid && !TestStr(tid, prev_tid)) {
                    LogError("Record entry thread mismatch");
                    io->SendError(409);
                    return false;
                }
                if (prev_store && !TestStr(fragment.store, prev_store)) {
                    LogError("Record entry store mismatch");
                    io->SendError(409);
                    return false;
                }

                prev_anchor = sqlite3_column_int64(stmt, 2);
            } else if (stmt.IsValid()) {
                prev_anchor = -1;
            } else {
                return false;
            }

            if (fragment.anchor != prev_anchor) {
                LogError("Record entry version mismatch");
                io->SendError(409);
                return false;
            }
        }

        // List known counters
        HashSet<const char *> prev_counters;
        {
            sq_Statement stmt;
            if (!instance->db->Prepare(R"(SELECT c.key
                                          FROM rec_threads t, json_each(t.counters) c
                                          WHERE tid = ?1)", &stmt, tid))
                return false;

            while (stmt.Step()) {
                const char *key = (const char *)sqlite3_column_text(stmt, 0);
                const char *copy = DuplicateString(key, io->Allocator()).ptr;

                prev_counters.Set(copy);
            }
        }

        // Deal with thread claim
        if (!stamp->HasPermission(UserPermission::DataRead)) {
            if (new_thread) {
                if (!instance->db->Run(R"(INSERT INTO ins_claims (userid, tid) VALUES (?1, ?2)
                                          ON CONFLICT DO NOTHING)",
                                       -session->userid, tid))
                    return false;
            } else {
                if (!claimed) {
                    LogError("You are not allowed to alter this record");
                    io->SendError(403);
                    return false;
                }
            }
        }
        if (session->userid > 0 && signup.enable) {
            int64_t userid = CreateInstanceUser(instance, signup.to);

            if (!userid)
                return false;

            if (!instance->db->Run(R"(INSERT INTO ins_claims (userid, tid) VALUES (?1, ?2)
                                      ON CONFLICT DO NOTHING)",
                                   -userid, tid))
                return false;
        }

        // Apply constraints
        if (!instance->db->Run("DELETE FROM seq_constraints WHERE eid = ?1", fragment.eid))
            return false;
        for (const DataConstraint &constraint: constraints) {
            bool success = instance->db->Run(R"(INSERT INTO seq_constraints (eid, store, key, mandatory, value)
                                                VALUES (?1, ?2, ?3, ?4, json_extract(?5, '$.' || ?3)))",
                                             fragment.eid, fragment.store, constraint.key, 0 + constraint.exists, fragment.data);

            if (!success) {
                LogError("Empty or non-unique value for '%1'", constraint.key);
                io->SendError(409);
                return false;
            }
        }

        // Insert entry fragment
        {
            sq_Statement stmt;
            if (!instance->db->Prepare(R"(INSERT INTO rec_fragments (previous, tid, eid, userid, username,
                                                                     mtime, fs, hid, summary, data, tags)
                                          VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11)
                                          RETURNING anchor)",
                                       &stmt, prev_anchor > 0 ? sq_Binding(prev_anchor) : sq_Binding(), tid,
                                       fragment.eid, session->userid, session->username, now,
                                       fragment.fs, fragment.hid, fragment.summary, fragment.data,
                                       TagsToJson(fragment.tags, io->Allocator())))
                return false;
            if (!stmt.GetSingleValue(&new_anchor))
                return false;
        }

        // Create or update store entry
        if (prev_anchor < 0) {
            if (!instance->db->Run(R"(INSERT INTO rec_entries (tid, eid, anchor, ctime, mtime, store,
                                                               deleted, summary, data, tags)
                                      VALUES (?1, ?2, ?3, ?4, ?4, ?5, ?6, ?7, ?8, ?9))",
                                   tid, fragment.eid, new_anchor, now, fragment.store,
                                   0 + !fragment.data.len, fragment.summary, fragment.data,
                                   TagsToJson(fragment.tags, io->Allocator())))
                return false;
        } else {
            if (!instance->db->Run(R"(UPDATE rec_entries SET anchor = ?2,
                                                             mtime = ?3,
                                                             deleted = ?4,
                                                             summary = ?5,
                                                             data = json_patch(IFNULL(data, json_object()), ?6),
                                                             tags = ?7
                                      WHERE eid = ?1)",
                                   fragment.eid, new_anchor, now, 0 + !fragment.data.len,
                                   fragment.summary, fragment.data, TagsToJson(fragment.tags, io->Allocator())))
                return false;
        }

        // Create or update thread if needed
        {
            int64_t sequence = -1;
            const char *hid = nullptr;

            if (!has_sequence && reservation >= 0) {
                sq_Statement stmt;
                if (!instance->db->Prepare(R"(UPDATE seq_counters SET state = state + 1
                                              WHERE key = '@sequence'
                                              RETURNING state)", &stmt))
                    return false;
                if (!stmt.GetSingleValue(&sequence))
                    return false;
            }

            if (fragment.hid) {
                hid = fragment.hid;
            } else if (sequence >= 0) {
                hid = Fmt(io->Allocator(), "%1", sequence).ptr;
            }

            if (!instance->db->Run(R"(INSERT INTO rec_threads (tid, counters, secrets, sequence, hid)
                                      VALUES (?1, '{}', '{}', ?2, ?3)
                                      ON CONFLICT DO UPDATE SET sequence = IFNULL(excluded.sequence, sequence),
                                                                hid = IFNULL(excluded.hid, hid))",
                                   tid, sequence >= 0 ? sq_Binding(sequence) : sq_Binding(), hid))
                return false;
        }

        // Update entry and fragment tags
        if (!instance->db->Run("DELETE FROM rec_tags WHERE eid = ?1", fragment.eid))
            return false;
        for (const char *tag: fragment.tags) {
            if (!instance->db->Run(R"(INSERT INTO rec_tags (tid, eid, name) VALUES (?1, ?2, ?3)
                                      ON CONFLICT (eid, name) DO NOTHING)",
                                   tid, fragment.eid, tag))
                return false;
        }

        // Update counters
        for (CounterInfo &counter: counters) {
            K_ASSERT(reservation >= 0);

            if (prev_counters.Find(counter.key))
                continue;

            int64_t state;
            {
                sq_Statement stmt;
                if (!instance->db->Prepare("SELECT state FROM seq_counters WHERE key = ?1", &stmt, counter.key))
                    return false;

                if (stmt.Step()) {
                    state = sqlite3_column_int64(stmt, 0);
                } else if (stmt.IsValid()) {
                    state = 0;
                } else {
                    return false;
                }
            }

            int value = RunCounter(counter, state, reservation, &state);

            if (!instance->db->Run(R"(UPDATE rec_threads SET counters = json_patch(counters, json_object(?2, ?3)),
                                                             secrets = json_patch(secrets, json_object(?2, ?4))
                                      WHERE tid = ?1)",
                                   tid, counter.key, !counter.secret ? sq_Binding(value) : sq_Binding(),
                                                     counter.secret ? sq_Binding(value) : sq_Binding()))
                return false;
            if (!instance->db->Run(R"(INSERT INTO seq_counters (key, state)
                                      VALUES (?1, ?2)
                                      ON CONFLICT DO UPDATE SET state = excluded.state)",
                                   counter.key, state))
                return false;
        }

        // Update publics
        if (!instance->db->Run("DELETE FROM rec_publics WHERE eid = ?1", fragment.eid))
            return false;
        for (const char *key: publics) {
            if (!instance->db->Run(R"(INSERT INTO rec_publics (tid, eid, key, path)
                                      VALUES (?1, ?2, ?3, '$.' || replace(?4, '.', '.$v.') || '.$v'))",
                                   tid, fragment.eid, key, key))
                return false;
        }

        // Update schedules
        if (reservation >= 0) {
            uint8_t changeset[32];
            FillRandomSafe(changeset);

            for (const ScheduleInfo &schedule: schedules) {
                if (!instance->db->Run(R"(INSERT INTO rec_schedules (tid, eid, store, date, period, quota,
                                                                     url, subject, html, text, ignore, changeset)
                                          VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, 0, ?11)
                                          ON CONFLICT (eid, store) DO UPDATE SET date = excluded.date,
                                                                                 period = excluded.period,
                                                                                 quota = excluded.quota,
                                                                                 url = excluded.url,
                                                                                 subject = excluded.subject,
                                                                                 html = excluded.html,
                                                                                 text = excluded.text,
                                                                                 changeset = excluded.changeset)",
                                       tid, fragment.eid, schedule.store, schedule.date,
                                       schedule.period ? sq_Binding(schedule.period) : sq_Binding(),
                                       schedule.count ? sq_Binding(schedule.count) : sq_Binding(),
                                       schedule.url, schedule.subject, schedule.html, schedule.text,
                                       sq_Binding(changeset)))
                    return false;
            }

            if (!instance->db->Run(R"(DELETE FROM rec_schedules
                                      WHERE eid = ?1 AND changeset IS NOT ?2)",
                                   fragment.eid, sq_Binding(changeset)))
                return false;
            if (!instance->db->Run(R"(DELETE FROM rec_schedules
                                      WHERE tid = ?1 AND
                                            store IN (SELECT store FROM rec_entries WHERE tid = ?1))",
                                   tid))
                return false;
        }

        // Insert blobs
        for (const BlobInfo &blob: blobs) {
            if (!instance->db->Run(R"(INSERT INTO rec_files (tid, eid, anchor, sha256, name)
                                      VALUES (?1, ?2, ?3, ?4, ?5))",
                                   tid, fragment.eid, new_anchor, blob.sha256, blob.name)) {
                if (sqlite3_extended_errcode(*instance->db) == SQLITE_CONSTRAINT_FOREIGNKEY) {
                    LogError("Blob '%1' does not exist", blob.sha256);
                    io->SendError(409);
                }

                return false;
            }
        }

        // Lock and unclaim, if needed
        if (lock >= 0 && !instance->db->Run(R"(UPDATE rec_threads SET lock = IFNULL(MIN(lock, ?2), ?3)
                                               WHERE tid = ?1)", tid, now + lock, now + lock))
            return false;
        if (!claim && !instance->db->Run("DELETE FROM ins_claims WHERE userid = ?1 AND tid = ?2",
                                         -session->userid, tid))
            return false;

        // Post signup mail
        if (signup_send) {
            if (!PostMail(signup.to, signup_mail))
                return false;
            LogDebug("Sent signup mail to '%1'", signup.to);
        }

        return true;
    });
    if (!success)
        return;

    const char *response = Fmt(io->Allocator(), "{ \"anchor\": %1 }", new_anchor).ptr;
    io->SendText(200, response, "application/json");
}

void HandleRecordDelete(http_IO *io, InstanceHolder *instance)
{
    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);
    const SessionStamp *stamp = session ? session->GetStamp(instance) : nullptr;

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!stamp || !stamp->HasPermission(UserPermission::DataDelete)) {
        LogError("User is not allowed to delete data");
        io->SendError(403);
        return;
    }

    const char *tid = nullptr;
    {
        bool success = http_ParseJson(io, Kibibytes(1), [&](json_Parser *json) {
            bool valid = true;

            for (json->ParseObject(); json->InObject(); ) {
                Span<const char> key = json->ParseKey();

                if (key == "tid") {
                    json->ParseString(&tid);
                } else {
                    json->UnexpectedKey(key);
                    valid = false;
                }
            }
            valid &= json->IsValid();

            if (valid) {
                valid &= CheckULID(tid);
            }

            return valid;
        });

        if (!success) {
            io->SendError(422);
            return;
        }
    }

    bool success = instance->db->Transaction([&]() {
        int64_t now = GetUnixTime();

        // Get existing thread entries
        sq_Statement stmt;
        if (!instance->db->Prepare(R"(SELECT IFNULL(t.lock, -1) AS lock,
                                             IIF(c.userid IS NOT NULL, 1, 0) AS claim,
                                             e.rowid, e.eid, e.anchor, e.tags
                                      FROM rec_threads t
                                      LEFT JOIN ins_claims c ON (c.userid = ?1 AND c.tid = t.tid)
                                      INNER JOIN rec_entries e ON (e.tid = t.tid)
                                      WHERE t.tid = ?2 AND e.deleted = 0)", &stmt))
            return false;
        sqlite3_bind_int64(stmt, 1, -session->userid);
        sqlite3_bind_text(stmt, 2, tid, -1, SQLITE_STATIC);

        // Check for lock and claim (if needed)
        if (stmt.Step()) {
            int64_t lock = sqlite3_column_int64(stmt, 0);
            bool claim = sqlite3_column_int(stmt, 1);

            if (!stamp->HasPermission(UserPermission::DataRead) && !claim) {
                LogError("Record does not exist");
                io->SendError(404);
                return false;
            }

            if (lock >= 0 && lock <= now) {
                LogError("This record is locked");
                io->SendError(403);
                return false;
            }
        } else if (stmt.IsValid()) {
            LogError("Record does not exist");
            io->SendError(404);
            return false;
        } else {
            return false;
        }

        // Delete individual entries
        do {
            int64_t e = sqlite3_column_int64(stmt, 2);
            const char *eid = (const char *)sqlite3_column_text(stmt, 3);
            int64_t prev_anchor = sqlite3_column_int64(stmt, 4);
            const char *tags = (const char *)sqlite3_column_text(stmt, 5);

            int64_t new_anchor;
            {
                sq_Statement stmt;
                if (!instance->db->Prepare(R"(INSERT INTO rec_fragments (previous, tid, eid, userid, username,
                                                                         mtime, fs, summary, data, tags)
                                              VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10)
                                              RETURNING anchor)",
                                           &stmt, prev_anchor, tid,
                                           eid, session->userid, session->username, now, nullptr,
                                           nullptr, nullptr, tags))
                    return false;
                if (!stmt.GetSingleValue(&new_anchor))
                    return false;
            }

            if (!instance->db->Run("UPDATE rec_entries SET deleted = 1, anchor = ?2 WHERE rowid = ?1",
                                   e, new_anchor))
                return false;

            if (!instance->db->Run("DELETE FROM seq_constraints WHERE eid = ?1", eid))
                return false;
        } while (stmt.Step());
        if (!stmt.IsValid())
            return false;

        // Delete thread itself
        if (!instance->db->Run(R"(UPDATE rec_threads SET deleted = 1 WHERE tid = ?1)", tid))
            return false;

        // Restart counters if no thread remains
        {
            sq_Statement stmt;
            if (!instance->db->Prepare("SELECT thread FROM rec_threads WHERE deleted IS NULL", &stmt))
                return false;

            if (!stmt.Step()) {
                if (!stmt.IsValid())
                    return false;

                if (!instance->db->Run("DELETE FROM seq_counters WHERE key <> '@sequence'"))
                    return false;
                if (!instance->db->Run("UPDATE seq_counters SET state = 0 WHERE key = '@sequence'"))
                    return false;
            }
        }

        return true;
    });
    if (!success)
        return;

    io->SendText(200, "{}", "application/json");
}

static void HandleLock(http_IO *io, InstanceHolder *instance, bool enable)
{
    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);
    const SessionStamp *stamp = session ? session->GetStamp(instance) : nullptr;

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!stamp || !stamp->HasPermission(UserPermission::DataSave)) {
        if (enable) {
            LogError("User is not allowed to lock records");
        } else {
            LogError("User is not allowed to unlock records");
        }
        io->SendError(403);
        return;
    }

    char tid[64] = {};
    {
        bool success = http_ParseJson(io, Kibibytes(1), [&](json_Parser *json) {
            bool valid = true;

            for (json->ParseObject(); json->InObject(); ) {
                Span<const char> key = json->ParseKey();

                if (key == "tid") {
                    Span<const char> str = nullptr;

                    if (json->ParseString(&str)) {
                        CopyString(str, tid);
                    }
                } else {
                    json->UnexpectedKey(key);
                    valid = false;
                }
            }
            valid &= json->IsValid();

            if (valid) {
                valid &= CheckULID(tid);
            }

            return valid;
        });

        if (!success) {
            io->SendError(422);
            return;
        }
    }

    bool success = instance->db->Transaction([&]() {
        int64_t now = GetUnixTime();

        sq_Statement stmt;
        if (!instance->db->Prepare(R"(SELECT IFNULL(t.lock, -1),
                                             IIF(c.userid IS NOT NULL, 1, 0) AS claim
                                      FROM rec_threads t
                                      LEFT JOIN ins_claims c ON (c.userid = ?1 AND c.tid = t.tid)
                                      WHERE t.tid = ?2)",
                                &stmt, -session->userid, tid))
            return false;

        if (!stmt.Step()) {
            if (stmt.IsValid()) {
                LogError("Thread '%1' does not exist", tid);
                io->SendError(404);
            }
            return false;
        }

        int64_t lock = sqlite3_column_int64(stmt, 0);
        bool locked = (lock >= 0 && lock <= now);
        bool claimed = sqlite3_column_int(stmt, 1);

        // Can we do it?
        if (!claimed && !stamp->HasPermission(UserPermission::DataRead)) {
            LogError("You are not allowed to alter this record");
            io->SendError(403);
            return false;
        }
        if (locked && !stamp->HasPermission(UserPermission::DataAudit)) {
            LogError("User is not allowed to unlock records");
            io->SendError(403);
            return false;
        }

        if (!instance->db->Run("UPDATE rec_threads SET lock = ?2 WHERE tid = ?1",
                               tid, enable ? sq_Binding(now) : sq_Binding()))
            return false;

        return true;
    });
    if (!success)
        return;

    io->SendText(200, "{}", "application/json");
}

void HandleRecordLock(http_IO *io, InstanceHolder *instance)
{
    HandleLock(io, instance, true);
}

void HandleRecordUnlock(http_IO *io, InstanceHolder *instance)
{
    HandleLock(io, instance, false);
}

void HandleRecordPublic(http_IO *io, InstanceHolder *instance)
{
    const http_RequestInfo &request = io->Request();

    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!session->HasPermission(instance, UserPermission::DataRead) &&
            !session->HasPermission(instance, UserPermission::DataSave)) {
        LogError("User is not allowed to read public values");
        io->SendError(403);
        return;
    }

    const char *store = request.GetQueryValue("store");
    if (!store) {
        LogError("Missing 'store' parameter");
        io->SendError(422);
        return;
    }

    sq_Statement stmt;
    if (!instance->db->Prepare(R"(SELECT e.rowid, p.key, json_quote(json_extract(e.data, p.path))
                                  FROM rec_entries e
                                  INNER JOIN rec_publics p ON (p.eid = e.eid)
                                  WHERE e.store = ?1 AND e.deleted = 0
                                  ORDER BY e.rowid)", &stmt, store))
        return;

    http_SendJson(io, 200, [&](json_Writer *json) {
        json->StartArray();

        if (stmt.Step()) {
            do {
                int64_t e = sqlite3_column_int64(stmt, 0);

                json->StartObject();

                do {
                    const char *key = (const char *)sqlite3_column_text(stmt, 1);
                    const char *value = (const char *)sqlite3_column_text(stmt, 2);

                    if (value) {
                        json->Key(key); json->Raw(value);
                    } else {
                        json->Key(key); json->Null();
                    }
                } while (stmt.Step() && sqlite3_column_int64(stmt, 0) == e);

                json->EndObject();
            } while (stmt.IsRow());
        }
        if (!stmt.IsValid())
            return;

        json->EndArray();
    });
}

void HandleBlobGet(http_IO *io, InstanceHolder *instance)
{
    const http_RequestInfo &request = io->Request();
    const char *url = request.path + 1 + instance->key.len;

    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);
    const SessionStamp *stamp = session ? session->GetStamp(instance) : nullptr;

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!stamp) {
        LogError("User is not allowed to access blobs");
        io->SendError(403);
        return;
    }

    K_ASSERT(StartsWith(url, "/blobs/"));

    Span<const char> tid;
    const char *sha256;
    bool download;
    {
        Span<const char> remain = url + 7;

        tid = SplitStr(remain, '/', &remain);

        if (!CheckULID(tid)) {
            io->SendError(422);
            return;
        }

        if (EndsWith(remain, "/download")) {
            sha256 = DuplicateString(remain.Take(0, remain.len - 9), io->Allocator()).ptr;
            download = true;
        } else {
            sha256 = remain.ptr;
            download = false;
        }
    }

    // Get filename and check permission
    sq_Statement stmt;
    if (stamp->HasPermission(UserPermission::DataRead)) {
        if (!instance->db->Prepare(R"(SELECT f.name
                                      FROM rec_files f
                                      INNER JOIN rec_entries e ON (e.eid = f.eid AND e.anchor = f.anchor)
                                      WHERE f.tid = ?1 AND f.sha256 = ?2)",
                                   &stmt, tid, sha256))
            return;
    } else {
        if (!instance->db->Prepare(R"(SELECT f.name
                                      FROM rec_files f
                                      INNER JOIN rec_entries e ON (e.eid = f.eid AND e.anchor = f.anchor)
                                      INNER JOIN ins_claims c ON (c.tid = e.tid)
                                      WHERE f.tid = ?1 AND f.sha256 = ?2 AND c.userid = ?3)",
                                   &stmt, tid, sha256, session->userid))
            return;
    }

    // Not allowed or file does not exist
    if (!stmt.Step()) {
        if (stmt.IsValid()) {
            LogError("File '%1' does not exist", sha256);
            io->SendError(404);
        }
        return;
    }

    const char *name = (const char *)sqlite3_column_text(stmt, 0);
    int64_t max_age = 28ll * 86400000;

    unsigned int flags = download ? (int)ServeFlag::Download : 0;
    ServeFile(io, instance, sha256, name, max_age, flags);
}

void HandleBlobPost(http_IO *io, InstanceHolder *instance)
{
    const http_RequestInfo &request = io->Request();

    if (!instance->settings.data_remote) {
        LogError("Records API is disabled in Offline mode");
        io->SendError(403);
        return;
    }

    RetainPtr<const SessionInfo> session = GetNormalSession(io, instance);

    if (!session) {
        LogError("User is not logged in");
        io->SendError(401);
        return;
    }
    if (!session->HasPermission(instance, UserPermission::DataSave)) {
        LogError("User is not allowed to save blobs");
        io->SendError(403);
        return;
    }

    const char *expect = request.GetQueryValue("sha256");
    CompressionType compression_type = CompressionType::None;
    const char *sha256 = nullptr;

    if (!PutFile(io, instance, compression_type, expect, &sha256))
        return;

    const char *response = Fmt(io->Allocator(), "{ \"sha256\": \"%1\" }", sha256).ptr;
    io->SendText(200, response, "application/json");
}

}
