#include "app_ble.h"
#include "app_sw.h"

#include <stdbool.h>
#include <stdint.h>

#include "esp_log.h"
#include "nvs_flash.h"

#include "esp_gap_ble_api.h"
#include "esp_ble_mesh_defs.h"
#include "esp_ble_mesh_common_api.h"
#include "esp_ble_mesh_networking_api.h"
#include "esp_ble_mesh_provisioning_api.h"
#include "esp_ble_mesh_config_model_api.h"
#include "esp_ble_mesh_generic_model_api.h"
#include "esp_ble_mesh_local_data_operation_api.h"
#include "esp_ble_mesh_health_model_api.h"

#define TAG "switch_ble"
#define CID_ESP 0x02E5

static uint8_t dev_uuid[16] = {0xdd, 0xdd};

static app_ble_cb_t callbacks;

static esp_ble_mesh_cfg_srv_t config_server = {
    .relay = ESP_BLE_MESH_RELAY_DISABLED,
    .beacon = ESP_BLE_MESH_BEACON_ENABLED,
    .friend_state = ESP_BLE_MESH_FRIEND_NOT_SUPPORTED,
    .gatt_proxy = ESP_BLE_MESH_GATT_PROXY_ENABLED,
    .default_ttl = 7,
    .net_transmit = ESP_BLE_MESH_TRANSMIT(2, 20),
    .relay_retransmit = ESP_BLE_MESH_TRANSMIT(2, 20),
};

ESP_BLE_MESH_MODEL_PUB_DEFINE(onoff_pub_0, 2 + 3, ROLE_NODE);

static esp_ble_mesh_gen_onoff_srv_t onoff_server = {
    .rsp_ctrl.get_auto_rsp = ESP_BLE_MESH_SERVER_AUTO_RSP,
    .rsp_ctrl.set_auto_rsp = ESP_BLE_MESH_SERVER_RSP_BY_APP,
    .rsp_ctrl.status_auto_rsp = ESP_BLE_MESH_SERVER_AUTO_RSP,
};

/* Generic OnOff Client: receives light status from the sensor */
ESP_BLE_MESH_MODEL_PUB_DEFINE(onoff_cli_pub, 2 + 1, ROLE_NODE);
static esp_ble_mesh_client_t onoff_client;

static uint8_t test_ids[] = {0, 1, 2};

ESP_BLE_MESH_MODEL_PUB_DEFINE(health_pub_0, 10, ROLE_NODE);

static esp_ble_mesh_health_srv_t health_server = {
    .health_test = {
        .id_count = ARRAY_SIZE(test_ids),
        .test_ids = test_ids,
        .company_id = CID_ESP,
    },
};

static esp_ble_mesh_model_t root_models[] = {
    ESP_BLE_MESH_MODEL_CFG_SRV(&config_server),
    ESP_BLE_MESH_MODEL_GEN_ONOFF_SRV(&onoff_pub_0, &onoff_server),
    ESP_BLE_MESH_MODEL_GEN_ONOFF_CLI(&onoff_cli_pub, &onoff_client),
    ESP_BLE_MESH_MODEL_HEALTH_SRV(&health_server, &health_pub_0),
};

static esp_ble_mesh_elem_t elements[] = {
    ESP_BLE_MESH_ELEMENT(0, root_models, ESP_BLE_MESH_MODEL_NONE),
};

static esp_ble_mesh_comp_t composition = {
    .cid = CID_ESP,
    .elements = elements,
    .element_count = ARRAY_SIZE(elements),
};

static esp_ble_mesh_prov_t provision = {
    .uuid = dev_uuid,
    .output_size = 0,
    .output_actions = 0,
};

/* Commands from the gateway (Generic OnOff Server) */
static void generic_server_cb(
    esp_ble_mesh_generic_server_cb_event_t event,
    esp_ble_mesh_generic_server_cb_param_t *param)
{
    esp_ble_mesh_model_t *model = &root_models[1];
    esp_ble_mesh_msg_ctx_t *ctx = &param->ctx;

    switch (event) {
    case ESP_BLE_MESH_GENERIC_SERVER_STATE_CHANGE_EVT:
    case ESP_BLE_MESH_GENERIC_SERVER_RECV_SET_MSG_EVT: {
        if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET ||
            ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK) {

            bool on;

            if (event == ESP_BLE_MESH_GENERIC_SERVER_RECV_SET_MSG_EVT) {
                on = param->value.set.onoff.onoff;
                onoff_server.state.onoff = on;
            } else {
                on = param->value.state_change.onoff_set.onoff;
            }

            if (callbacks.sw_set != NULL) {
                callbacks.sw_set(on);
            }

            if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET) {
                esp_err_t err = esp_ble_mesh_server_model_send_msg(
                    model, ctx,
                    ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_STATUS,
                    sizeof(on), (uint8_t *)&on);

                if (err != ESP_OK) {
                    ESP_LOGE(TAG, "Failed to send OnOff status: %s",
                             esp_err_to_name(err));
                }
            }

            ESP_LOGI(TAG, "Received Generic OnOff command: %s",
                     on ? "ON" : "OFF");
        }
        break;
    }

    default:
        ESP_LOGW(TAG, "Unexpected server event (%d)", event);
        break;
    }
}

/* Notifications from the light sensor (Generic OnOff Client) */
static void generic_client_cb(
    esp_ble_mesh_generic_client_cb_event_t event,
    esp_ble_mesh_generic_client_cb_param_t *param)
{
    switch (event) {
    case ESP_BLE_MESH_GENERIC_CLIENT_PUBLISH_EVT: {
        if (param->params->opcode == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_STATUS &&
            param->status_cb.onoff_status.present_onoff <= 1) {

            bool on = param->status_cb.onoff_status.present_onoff;

            if (callbacks.sw_set != NULL) {
                callbacks.sw_set(on);
            }

            ESP_LOGI(TAG, "Light sensor notification: %s",
                     on ? "ON" : "OFF");
        }
        break;
    }

    default:
        break;
    }
}

static void init_nvs(void)
{
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }

    ESP_ERROR_CHECK(err);
}

void init_ble(app_ble_cb_t cbs)
{
    callbacks = cbs;

    appble_attn_cbs_t attn_cbs = {
        .attn_on = callbacks.attn_on,
        .attn_off = callbacks.attn_off,
    };

    appble_set_attn_cbs(attn_cbs);

    init_nvs();

    if (appble_bt_init() != ESP_OK) {
        ESP_LOGE(TAG, "Bluetooth initialization failed");
        return;
    }

    appble_get_dev_uuid(dev_uuid);

    esp_ble_mesh_register_prov_callback(appble_provisioning_handler);
    esp_ble_mesh_register_config_server_callback(appble_config_handler);
    esp_ble_mesh_register_generic_server_callback(generic_server_cb);
    esp_ble_mesh_register_generic_client_callback(generic_client_cb);
    esp_ble_mesh_register_health_server_callback(appble_health_evt_handler);

    esp_err_t err = esp_ble_mesh_init(&provision, &composition);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BLE Mesh initialization failed: %s",
                 esp_err_to_name(err));
        return;
    }

    err = esp_ble_mesh_node_prov_enable(
        ESP_BLE_MESH_PROV_ADV | ESP_BLE_MESH_PROV_GATT);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to enable Mesh provisioning: %s",
                 esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "BLE Mesh Switch initialized");
}