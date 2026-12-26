#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "app_internal.h"
#include "../../include/fyxjn_cluster.h"
#include "../../include/fyxjn_log.h"
#include "../../include/fyxjn_msgpack.h"
#include "../core/internal.h"

#include <stdio.h>
#include <string.h>

#define MOD "cluster"

enum { ALIVE = 0, SUSPECT = 1, DEAD = 2 };
static const char* status_names[] = {"alive", "suspect", "dead"};

typedef struct {
    char id[17];
    char name[64];
    char gossip[96];
    char http[128];
    uint64_t heartbeat;
    double load;
    int status;
    uint64_t last_seen_ms;
} member;

struct fyxjn_cluster {
    fyxjn_app* app;
    member self;
    member* members;
    int count, cap;
    char** seeds;
    int nseeds;
    int interval_ms, suspect_ms, dead_ms;
    struct mg_connection* udp;
    bool stopped;
    fyxjn_mutex lock;
};

static member* find_member(fyxjn_cluster* c, const char* id) {
    for (int i = 0; i < c->count; i++)
        if (strcmp(c->members[i].id, id) == 0) return &c->members[i];
    return NULL;
}

static void copy_field(char* dst, size_t n, const fyxjn_value* obj, const char* key) {
    const char* s = fyxjn_get_string(obj, key);
    if (s) snprintf(dst, n, "%s", s);
}

static void merge(fyxjn_cluster* c, const fyxjn_value* msg) {
    const fyxjn_value* list = fyxjn_get_member(msg, "members");
    if (!list || list->type != FYXJN_ARRAY) return;
    uint64_t now = fyxjn_now_ms();
    fyxjn_mutex_lock(&c->lock);
    for (int i = 0; i < list->as.array.count; i++) {
        const fyxjn_value* m = list->as.array.items[i];
        const char* id = fyxjn_get_string(m, "id");
        if (!id || strlen(id) >= sizeof(c->self.id) || strcmp(id, c->self.id) == 0) continue;
        uint64_t hb = (uint64_t)fyxjn_get_number(m, "hb");
        member* e = find_member(c, id);
        if (!e) {
            if (c->count == c->cap) {
                int ncap = c->cap ? c->cap * 2 : 8;
                member* g = realloc(c->members, sizeof(member) * (size_t)ncap);
                if (!g) break;
                c->members = g;
                c->cap = ncap;
            }
            e = &c->members[c->count++];
            memset(e, 0, sizeof(*e));
            snprintf(e->id, sizeof(e->id), "%s", id);
            FYXJN_INFO(MOD, "discovered peer %s", id);
        } else if (hb <= e->heartbeat) {
            continue; /* Stale gossip */
        }
        e->heartbeat = hb;
        e->load = fyxjn_get_number(m, "load");
        copy_field(e->name, sizeof(e->name), m, "name");
        copy_field(e->gossip, sizeof(e->gossip), m, "gossip");
        copy_field(e->http, sizeof(e->http), m, "http");
        if (e->status != ALIVE) FYXJN_INFO(MOD, "peer %s is alive again", e->id);
        e->status = ALIVE;
        e->last_seen_ms = now;
    }
    fyxjn_mutex_unlock(&c->lock);
}

static void udp_in(struct mg_connection* conn, int ev, void* ev_data) {
    (void)ev_data;
    if (ev != MG_EV_READ) return;
    fyxjn_cluster* c = conn->fn_data;
    if (!c->stopped && conn->recv.len > 0 && conn->recv.len <= 64 * 1024) {
        fyxjn_value* msg = NULL;
        if (conn->recv.buf[0] == '{') { /* Protocol v1: JSON text (older nodes) */
            fyxjn_parse_options o = fyxjn_parse_options_default();
            o.max_depth = 8;
            o.max_input_size = 64 * 1024;
            fyxjn_result r = fyxjn_parse_ex((const char*)conn->recv.buf, conn->recv.len, &o);
            msg = r.root;
        } else { /* Protocol v2: MessagePack (a map never starts with '{') */
            fyxjn_error err;
            msg = fyxjn_msgpack_decode(conn->recv.buf, conn->recv.len, &err);
        }
        if (msg) {
            const char* t = fyxjn_get_string(msg, "t");
            if (t && strcmp(t, "fyxjn-gossip") == 0) merge(c, msg);
        }
        fyxjn_free_value(msg);
    }
    conn->recv.len = 0;
}

static fyxjn_value* member_value(const member* m, bool self, uint64_t now) {
    fyxjn_value* o = fyxjn_new_object();
    if (!o) return NULL;
    fyxjn_object_set_string(o, "id", m->id);
    fyxjn_object_set_string(o, "name", m->name);
    fyxjn_object_set_string(o, "gossip", m->gossip);
    fyxjn_object_set_string(o, "http", m->http);
    fyxjn_object_set_number(o, "hb", (double)m->heartbeat);
    fyxjn_object_set_number(o, "load", m->load);
    if (now) {
        fyxjn_object_set_string(o, "status", status_names[m->status]);
        fyxjn_object_set_number(o, "last_seen_ms_ago", self ? 0 : (double)(now - m->last_seen_ms));
        fyxjn_object_set_bool(o, "self", self);
    }
    return o;
}

static void send_to(fyxjn_cluster* c, const char* addr, const void* payload, size_t len) {
    struct mg_connection* out = mg_connect(&c->app->mgr, addr, NULL, NULL);
    if (!out) return;
    mg_send(out, payload, len);
    out->is_draining = 1;
}

static double local_load(fyxjn_cluster* c) {
    double load = 0;
    fyxjn_pool* p = fyxjn_app_pool(c->app);
    if (p) {
        fyxjn_pool_stats ps;
        fyxjn_pool_stats_get(p, &ps);
        load = ps.queue_capacity ? (double)ps.queued / ps.queue_capacity : 0;
        if (ps.threads) load += (double)ps.active / ps.threads;
    }
    return load + fyxjn_app_eco_level(c->app);
}

static void gossip_tick(fyxjn_app* app, void* user) {
    (void)app;
    fyxjn_cluster* c = user;
    if (c->stopped) return;
    uint64_t now = fyxjn_now_ms();
    c->self.heartbeat++;
    c->self.load = local_load(c);
    c->self.last_seen_ms = now;

    fyxjn_value* msg = fyxjn_new_object();
    fyxjn_object_set_string(msg, "t", "fyxjn-gossip");
    fyxjn_object_set_number(msg, "v", 2);
    fyxjn_value* list = fyxjn_new_array();
    fyxjn_array_push(list, member_value(&c->self, true, 0));

    const char* targets[3];
    int ntargets = 0, alive = 0;
    fyxjn_mutex_lock(&c->lock);
    for (int i = 0; i < c->count; i++) {
        member* m = &c->members[i];
        uint64_t age = now - m->last_seen_ms;
        int st = age >= (uint64_t)c->dead_ms ? DEAD : age >= (uint64_t)c->suspect_ms ? SUSPECT : ALIVE;
        if (st != m->status) FYXJN_WARN(MOD, "peer %s is now %s", m->id, status_names[st]);
        m->status = st;
        if (st == DEAD) continue;
        fyxjn_array_push(list, member_value(m, false, 0));
        if (st == ALIVE) alive++;
    }
    /* Pick up to three random alive peers as gossip targets. */
    for (int tries = 0; tries < 8 && ntargets < 3 && alive > 0; tries++) {
        uint32_t r = 0;
        mg_random(&r, sizeof(r));
        member* m = &c->members[r % (uint32_t)c->count];
        if (m->status != ALIVE || !m->gossip[0]) continue;
        bool dup = false;
        for (int k = 0; k < ntargets; k++) dup |= targets[k] == m->gossip;
        if (!dup) targets[ntargets++] = m->gossip;
    }
    fyxjn_mutex_unlock(&c->lock);
    fyxjn_object_set(msg, "members", list);
    size_t len = 0;
    /* Binary gossip: MessagePack is smaller and cheaper to decode than JSON. */
    uint8_t* payload = fyxjn_msgpack_encode(msg, &len);
    fyxjn_free_value(msg);
    if (!payload) return;
    for (int k = 0; k < ntargets; k++) send_to(c, targets[k], payload, len);
    if (alive == 0 || c->self.heartbeat % 10 == 0) /* Re-join through seeds when isolated */
        for (int s = 0; s < c->nseeds; s++) send_to(c, c->seeds[s], payload, len);
    free(payload);
}

fyxjn_cluster* fyxjn_cluster_start(fyxjn_app* app, const fyxjn_cluster_config* cfg, fyxjn_error* err) {
    fyxjn_error_clear(err);
    if (!app || !cfg || !cfg->bind_url) { fyxjn_error_set(err, FYXJN_ERR_NULL_INPUT, NULL); return NULL; }
    fyxjn_cluster* c = calloc(1, sizeof(*c));
    if (!c) { fyxjn_error_set(err, FYXJN_ERR_OUT_OF_MEMORY, NULL); return NULL; }
    c->app = app;
    fyxjn_mutex_init(&c->lock);
    c->interval_ms = cfg->gossip_interval_ms > 0 ? cfg->gossip_interval_ms : 1000;
    c->suspect_ms = cfg->suspect_after_ms > 0 ? cfg->suspect_after_ms : 5000;
    c->dead_ms = cfg->dead_after_ms > 0 ? cfg->dead_after_ms : 15000;
    unsigned char rnd[8];
    mg_random(rnd, sizeof(rnd));
    for (int i = 0; i < 8; i++) snprintf(c->self.id + i * 2, 3, "%02x", rnd[i]);
    snprintf(c->self.name, sizeof(c->self.name), "%s", cfg->node_name ? cfg->node_name : c->self.id);
    snprintf(c->self.http, sizeof(c->self.http), "%s", cfg->http_addr ? cfg->http_addr : "");
    if (cfg->advertise_addr) {
        snprintf(c->self.gossip, sizeof(c->self.gossip), "%s", cfg->advertise_addr);
    } else { /* Derive a loopback address from the bind URL */
        const char* b = cfg->bind_url;
        const char* zero = strstr(b, "0.0.0.0");
        if (zero) snprintf(c->self.gossip, sizeof(c->self.gossip), "%.*s127.0.0.1%s", (int)(zero - b), b, zero + 7);
        else snprintf(c->self.gossip, sizeof(c->self.gossip), "%s", b);
    }
    if (cfg->seed_count > 0) {
        c->seeds = calloc((size_t)cfg->seed_count, sizeof(char*));
        for (int i = 0; c->seeds && i < cfg->seed_count; i++)
            if (cfg->seeds[i]) c->seeds[c->nseeds++] = fyxjn_strdup(cfg->seeds[i]);
    }
    c->udp = mg_listen(&app->mgr, cfg->bind_url, udp_in, c);
    if (!c->udp) {
        fyxjn_error_set(err, FYXJN_ERR_NETWORK, "cannot bind gossip socket on %s", cfg->bind_url);
        fyxjn_cluster_free_internal(c);
        return NULL;
    }
    fyxjn_app_add_timer(app, (unsigned)c->interval_ms, gossip_tick, c);
    if (app->cluster) fyxjn_cluster_stop(app->cluster);
    app->cluster = c;
    FYXJN_INFO(MOD, "node %s (%s) gossiping on %s, %d seed(s)", c->self.id, c->self.name, c->self.gossip, c->nseeds);
    return c;
}

fyxjn_value* fyxjn_cluster_members(fyxjn_cluster* c) {
    fyxjn_value* arr = fyxjn_new_array();
    if (!c || !arr) return arr;
    uint64_t now = fyxjn_now_ms();
    c->self.last_seen_ms = now;
    fyxjn_array_push(arr, member_value(&c->self, true, now));
    fyxjn_mutex_lock(&c->lock);
    for (int i = 0; i < c->count; i++) fyxjn_array_push(arr, member_value(&c->members[i], false, now));
    fyxjn_mutex_unlock(&c->lock);
    return arr;
}

const char* fyxjn_cluster_node_id(const fyxjn_cluster* c) { return c ? c->self.id : NULL; }

int fyxjn_cluster_alive_count(fyxjn_cluster* c) {
    if (!c) return 0;
    int n = 1;
    fyxjn_mutex_lock(&c->lock);
    for (int i = 0; i < c->count; i++) n += c->members[i].status == ALIVE;
    fyxjn_mutex_unlock(&c->lock);
    return n;
}

bool fyxjn_cluster_least_loaded(fyxjn_cluster* c, char* http_addr, size_t n) {
    if (!c || !http_addr || !n) return false;
    bool found = false;
    double best = local_load(c);
    fyxjn_mutex_lock(&c->lock);
    for (int i = 0; i < c->count; i++) {
        member* m = &c->members[i];
        if (m->status == ALIVE && m->http[0] && m->load < best) {
            best = m->load;
            snprintf(http_addr, n, "%s", m->http);
            found = true;
        }
    }
    fyxjn_mutex_unlock(&c->lock);
    return found;
}

void fyxjn_cluster_stop(fyxjn_cluster* c) {
    if (!c || c->stopped) return;
    c->stopped = true;
    if (c->udp) c->udp->is_closing = 1;
    c->udp = NULL;
}

void fyxjn_cluster_free_internal(void* p) {
    fyxjn_cluster* c = p;
    if (!c) return;
    for (int i = 0; i < c->nseeds; i++) free(c->seeds[i]);
    free(c->seeds);
    free(c->members);
    fyxjn_mutex_destroy(&c->lock);
    free(c);
}
