/* SPIFFS + Wi-Fi + HTTP Server Example for ESP32
   This example code is in the Public Domain (or CC0 licensed, at your option.)
*/

#include <stdio.h>
#include <string.h>
#include <sys/unistd.h>
#include <sys/stat.h>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_http_server.h"

static const char *TAG = "example";

// Wi-Fi конфигурация
#define EXAMPLE_WIFI_SSID      "sofa_2001"
#define EXAMPLE_WIFI_PASS      "71828182846"

static httpd_handle_t server = NULL;

/* Обработчик для /image.jpg */
static esp_err_t jpg_handler(httpd_req_t *req)
{
    FILE* f = fopen("/spiffs/image.jpg", "rb");
    if (!f) {
        ESP_LOGE(TAG, "Failed to open image.jpg");
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Image not found");
        return ESP_FAIL;
    }

    // Получаем размер файла
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);

    // Устанавливаем заголовок Content-Type
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Content-Length", "182719"); // Можно убрать, если читаем по кускам

    // Читаем и отправляем файл по частям (чтобы не переполнять память)
    #define CHUNK_SIZE 1024
    char buffer[CHUNK_SIZE];
    size_t read_bytes;

    while ((read_bytes = fread(buffer, 1, CHUNK_SIZE, f)) > 0) {
        if (httpd_resp_send_chunk(req, buffer, read_bytes) != ESP_OK) {
            fclose(f);
            return ESP_FAIL;
        }
    }

    // Отправляем последний пустой чанк — завершаем ответ
    httpd_resp_send_chunk(req, NULL, 0);

    fclose(f);
    return ESP_OK;
}

/* Обработчик для корневой страницы / */
static esp_err_t root_handler(httpd_req_t *req)
{
    const char* html = "<!DOCTYPE html><html><head><title>ESP32 Image Server</title></head>"
                       "<body><h1>Image from ESP32 SPIFFS</h1>"
                       "<img src=\"/image.jpg\" alt=\"Image\" style=\"max-width:100%;\" />"
                       "</body></html>";

    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, html, strlen(html));
    return ESP_OK;
}

/* Регистрация URI-обработчиков */
static void register_server_uris(httpd_handle_t server)
{
    httpd_uri_t jpg_uri = {
        .uri       = "/image.jpg",
        .method    = HTTP_GET,
        .handler   = jpg_handler,
        .user_ctx  = NULL
    };

    httpd_uri_t root_uri = {
        .uri       = "/",
        .method    = HTTP_GET,
        .handler   = root_handler,
        .user_ctx  = NULL
    };

    httpd_register_uri_handler(server, &jpg_uri);
    httpd_register_uri_handler(server, &root_uri);
}

/* Запуск HTTP-сервера */
static httpd_handle_t start_webserver(void)
{
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;

    if (httpd_start(&server, &config) == ESP_OK) {
        register_server_uris(server);
        return server;
    }
    return NULL;
}

/* Остановка HTTP-сервера */
static void stop_webserver(httpd_handle_t server)
{
    if (server) {
        httpd_stop(server);
    }
}

/* События Wi-Fi */
static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                                int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGI(TAG, "Disconnected. Reconnecting...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));

        // Запускаем веб-сервер, как только получили IP
        server = start_webserver();
    }
}

/* Инициализация Wi-Fi */
static void wifi_init_sta(void)
{
    esp_netif_create_default_wifi_sta();
	esp_netif_dhcpc_start(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"));	

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    esp_event_handler_instance_register(WIFI_EVENT,
                                        ESP_EVENT_ANY_ID,
                                        &wifi_event_handler,
                                        NULL,
                                        &instance_any_id);
    esp_event_handler_instance_register(IP_EVENT,
                                        IP_EVENT_STA_GOT_IP,
                                        &wifi_event_handler,
                                        NULL,
                                        &instance_got_ip);

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = EXAMPLE_WIFI_SSID,
            .password = EXAMPLE_WIFI_PASS,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
        },
    };

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();

    ESP_LOGI(TAG, "Connecting to WiFi: %s", EXAMPLE_WIFI_SSID);
}

void app_main(void)
{
    // Инициализация NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // Инициализация Wi-Fi
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_sta();

    // Инициализация SPIFFS
    ESP_LOGI(TAG, "Initializing SPIFFS");

    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = "storage",  // ← Важно: совпадает с partitions.csv
        .max_files = 5,
        .format_if_mount_failed = false  // ← Лучше false, чтобы не стереть файлы случайно
    };

    ret = esp_vfs_spiffs_register(&conf);

    if (ret != ESP_OK) {
        if (ret == ESP_FAIL) {
            ESP_LOGE(TAG, "Failed to mount or format filesystem");
        } else if (ret == ESP_ERR_NOT_FOUND) {
            ESP_LOGE(TAG, "Failed to find SPIFFS partition");
        } else {
            ESP_LOGE(TAG, "Failed to initialize SPIFFS (%s)", esp_err_to_name(ret));
        }
        return;
    }

    // Проверяем, что image.jpg существует
    struct stat st;
    if (stat("/spiffs/image.jpg", &st) != 0) {
        ESP_LOGE(TAG, "image.jpg not found in SPIFFS!");
        return;
    }
    ESP_LOGI(TAG, "image.jpg found, size: %ld bytes", st.st_size);

    // Сервер запустится автоматически после получения IP (см. wifi_event_handler)
}