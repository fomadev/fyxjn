/*
 * Experimental decentralized clustering: a UDP gossip protocol through which
 * FyxJn instances discover each other without a central server, share their
 * load, and detect failed peers (alive -> suspect -> dead).
 *
 * Gossip messages are MessagePack maps (protocol v2). Nodes still accept the
 * JSON messages (protocol v1) of older versions, so a cluster can be upgraded
 * one node at a time.
 */
#ifndef FYXJN_CLUSTER_H
#define FYXJN_CLUSTER_H

#include "fyxjn_http.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char* bind_url;        /* e.g. "udp://0.0.0.0:7946" */
    const char* advertise_addr;  /* Gossip address peers should use, e.g. "udp://10.0.0.5:7946" */
    const char* http_addr;       /* HTTP address announced to peers */
    const char* node_name;       /* Defaults to a random id */
    const char** seeds;          /* Gossip addresses to join, e.g. "udp://10.0.0.6:7946" */
    int seed_count;
    int gossip_interval_ms;      /* Default 1000 */
    int suspect_after_ms;        /* Default 5000 */
    int dead_after_ms;           /* Default 15000 */
} fyxjn_cluster_config;

typedef struct fyxjn_cluster fyxjn_cluster;

fyxjn_cluster* fyxjn_cluster_start(fyxjn_app* app, const fyxjn_cluster_config* cfg, fyxjn_error* err);
fyxjn_value*   fyxjn_cluster_members(fyxjn_cluster* c);       /* Array of member objects */
const char*   fyxjn_cluster_node_id(const fyxjn_cluster* c);
int           fyxjn_cluster_alive_count(fyxjn_cluster* c);
bool          fyxjn_cluster_least_loaded(fyxjn_cluster* c, char* http_addr, size_t n); /* Best peer for offloading */
void          fyxjn_cluster_stop(fyxjn_cluster* c);

#ifdef __cplusplus
}
#endif

#endif
