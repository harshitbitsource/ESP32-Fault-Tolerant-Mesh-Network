#include "mesh_network.h"
#include <esp_log.h>
#include <nvs_flash.h>
#include <esp_wifi.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_mesh.h>
#include <string.h>
#include <cstdio>

static const char *TAG = "mesh_network";
static const char *MESH_SSID = "ESP32_MESH_NETWORK";
static const char *MESH_PASSWORD = "esp32meshpass";
static MeshNetwork *s_mesh_instance = nullptr;

static const mesh_cfg_t MESH_CONFIG = {
    .route_table_size = 30,
    .rtcm = MESH_ROUTER_CONN_DISABLE,
    .mesh_ap = {
        .ssid_len = 0,
        .channel = 0,
        .ssid = "",
        .password = "",
        .authmode = WIFI_AUTH_WPA2_PSK,
        .max_connection = 6,
    },
    .mesh_ap_authmode = WIFI_AUTH_WPA2_PSK,
    .mesh_ap_max_connection = 6,
    .max_layer = 6,
    .xon = 1,
};

MeshNetwork::MeshNetwork() {
    self_state_.node_id = calculateNodeId();
    self_state_.priority = esp_random() % 100 + 1;
    self_state_.is_master = false;
    self_state_.last_seen_ms = esp_log_early_timestamp();
    s_mesh_instance = this;
}

MeshNetwork::~MeshNetwork() {
    esp_mesh_deinit();
    if (s_mesh_instance == this) {
        s_mesh_instance = nullptr;
    }
}

void MeshNetwork::start() {
    initializeNvs();
    initializeWifi();
    initializeMesh();
    initializeMeshCallbacks();

    xTaskCreatePinnedToCore(broadcastTask, "broadcastTask", 4096, this, 5, nullptr, 1);
}

void MeshNetwork::initializeNvs() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

void MeshNetwork::initializeWifi() {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_mesh();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_start());
}

void MeshNetwork::initializeMesh() {
    mesh_cfg_t cfg = MESH_CONFIG;
    memcpy(cfg.mesh_ap.ssid, MESH_SSID, strlen(MESH_SSID));
    memcpy(cfg.mesh_ap.password, MESH_PASSWORD, strlen(MESH_PASSWORD));
    cfg.mesh_ap.ssid_len = strlen(MESH_SSID);
    cfg.mesh_ap.channel = 0;

    ESP_ERROR_CHECK(esp_mesh_init());
    ESP_ERROR_CHECK(esp_mesh_set_max_layer(cfg.max_layer));
    ESP_ERROR_CHECK(esp_mesh_set_ap_authmode(cfg.mesh_ap.authmode));
    ESP_ERROR_CHECK(esp_mesh_set_ap_connection(cfg.mesh_ap.max_connection));
    ESP_ERROR_CHECK(esp_mesh_set_config(&cfg));
    ESP_ERROR_CHECK(esp_mesh_start());

    ESP_LOGI(TAG, "Mesh started: node_id=%u priority=%u", self_state_.node_id, self_state_.priority);
}

void MeshNetwork::initializeMeshCallbacks() {
    ESP_ERROR_CHECK(esp_event_handler_register(MESH_EVENT, ESP_EVENT_ANY_ID, meshEventHandler, nullptr));
    ESP_ERROR_CHECK(esp_mesh_set_data_callback(meshDataCallback));
}

void MeshNetwork::broadcastMessage(const std::string &payload) {
    sendApplicationBroadcast(payload);
}

void MeshNetwork::updateElection(const MeshNodeState &node_state) {
    std::lock_guard<std::mutex> lock(node_mutex_);
    nodes_[node_state.node_id] = node_state;
    evaluateMaster();
}

void MeshNetwork::evaluateMaster() {
    uint32_t highest_priority = self_state_.priority;
    uint32_t candidate_id = self_state_.node_id;

    const uint32_t now_ms = esp_log_early_timestamp();
    for (auto it = nodes_.begin(); it != nodes_.end();) {
        if (now_ms - it->second.last_seen_ms > 20000) {
            ESP_LOGW(TAG, "Removing stale node %u", it->second.node_id);
            it = nodes_.erase(it);
            continue;
        }
        if (it->second.priority > highest_priority ||
            (it->second.priority == highest_priority && it->second.node_id > candidate_id)) {
            highest_priority = it->second.priority;
            candidate_id = it->second.node_id;
        }
        ++it;
    }

    const bool did_have_master = is_master_;
    if (candidate_id == self_state_.node_id) {
        is_master_ = true;
        self_state_.is_master = true;
        if (!did_have_master) {
            ESP_LOGI(TAG, "Elected master: node_id=%u priority=%u", self_state_.node_id, self_state_.priority);
        }
    } else {
        is_master_ = false;
        self_state_.is_master = false;
        if (did_have_master) {
            ESP_LOGI(TAG, "Master changed to node %u", candidate_id);
        }
    }
}

void MeshNetwork::processIncomingMessage(const std::string &message, const mesh_addr_t *from) {
    ESP_LOGI(TAG, "Received message: %s", message.c_str());
    if (message.rfind("ELECTION:", 0) == 0) {
        MeshNodeState node;
        node.node_id = 0;
        node.priority = 0;
        sscanf(message.c_str() + 9, "%u:%u", &node.node_id, &node.priority);
        node.last_seen_ms = esp_log_early_timestamp();
        node.is_master = false;
        node.mac = macToString(from->addr);
        updateElection(node);
        return;
    }

    if (message.rfind("BROADCAST:", 0) == 0) {
        ESP_LOGI(TAG, "Application broadcast received from %s: %s", macToString(from->addr).c_str(), message.substr(10).c_str());
    }
}

void MeshNetwork::sendElectionMessage() {
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "ELECTION:%010u:%010u", self_state_.node_id, self_state_.priority);
    mesh_data_t data = {};
    data.size = strlen(buffer) + 1;
    data.proto = MESH_PROTO_BIN;
    data.tos = MESH_DATA_P2P;
    ESP_ERROR_CHECK(esp_mesh_send(nullptr, &data, nullptr, 0, portMAX_DELAY));
}

void MeshNetwork::sendApplicationBroadcast(const std::string &payload) {
    std::string message = "BROADCAST:" + payload;
    mesh_data_t data = {};
    data.size = message.size() + 1;
    data.proto = MESH_PROTO_BIN;
    data.tos = MESH_DATA_P2P;
    ESP_ERROR_CHECK(esp_mesh_send(nullptr, &data, nullptr, 0, portMAX_DELAY));
}

uint32_t MeshNetwork::calculateNodeId() const {
    uint32_t node_id = 0;
    uint8_t mac[6] = {};
    esp_efuse_mac_get_default(mac);
    for (int i = 0; i < 4; ++i) {
        node_id = (node_id << 8) | mac[i + 2];
    }
    return node_id;
}

std::string MeshNetwork::macToString(const uint8_t *mac) const {
    char buffer[18];
    snprintf(buffer, sizeof(buffer), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return std::string(buffer);
}

void MeshNetwork::broadcastTask(void *arg) {
    MeshNetwork *network = static_cast<MeshNetwork *>(arg);
    while (true) {
        network->sendElectionMessage();
        if (network->is_master_) {
            network->sendApplicationBroadcast("MASTER_HEARTBEAT");
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

void MeshNetwork::meshDataCallback(mesh_addr_t *from, mesh_data_t *data) {
    if (!s_mesh_instance || data == nullptr || from == nullptr) {
        return;
    }
    std::string message(reinterpret_cast<const char *>(data->data), data->size);
    s_mesh_instance->processIncomingMessage(message, from);
}

void MeshNetwork::meshEventHandler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    switch (event_id) {
        case MESH_EVENT_PARENT_CONNECTED:
            ESP_LOGI(TAG, "Mesh parent connected");
            break;
        case MESH_EVENT_PARENT_DISCONNECTED:
            ESP_LOGW(TAG, "Mesh parent disconnected");
            break;
        case MESH_EVENT_LAYER_READY:
            ESP_LOGI(TAG, "Mesh layer ready");
            break;
        case MESH_EVENT_ROOT_GOT_IP:
            ESP_LOGI(TAG, "Mesh root got IP");
            break;
        case MESH_EVENT_ROUTING_TABLE_ADD:
        case MESH_EVENT_ROUTING_TABLE_REMOVE:
            ESP_LOGI(TAG, "Mesh routing table changed");
            break;
        default:
            ESP_LOGW(TAG, "Unhandled mesh event %d", event_id);
            break;
    }
}
