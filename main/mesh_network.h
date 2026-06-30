#pragma once

#include <esp_mesh.h>
#include <esp_event.h>
#include <esp_wifi.h>
#include <string>
#include <map>
#include <mutex>

struct MeshNodeState {
    uint32_t node_id;
    uint32_t priority;
    uint32_t last_seen_ms;
    bool is_master;
    std::string mac;
};

class MeshNetwork {
public:
    MeshNetwork();
    ~MeshNetwork();

    void start();
    void broadcastMessage(const std::string &payload);

private:
    void initializeNvs();
    void initializeWifi();
    void initializeMesh();
    void initializeMeshCallbacks();
    void updateElection(const MeshNodeState &node_state);
    void evaluateMaster();
    void processIncomingMessage(const std::string &message, const mesh_addr_t *from);
    void sendElectionMessage();
    void sendApplicationBroadcast(const std::string &payload);
    uint32_t calculateNodeId() const;
    std::string macToString(const uint8_t *mac) const;

    static void broadcastTask(void *arg);
    static void meshDataCallback(mesh_addr_t *from, mesh_data_t *data);
    static void meshEventHandler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data);

    MeshNodeState self_state_;
    std::map<uint32_t, MeshNodeState> nodes_;
    std::mutex node_mutex_;
    bool is_master_{false};
};
