#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_http_server.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include <time.h>
#include <sys/time.h>
#include "nvs.h"

static const char *TAG = "GPIO";
constexpr gpio_num_t LED_PIN = GPIO_NUM_8;

static bool wifi_connected = false;
static bool sntp_initialized = false;
static esp_timer_handle_t minute_timer;
static TaskHandle_t sensor_task_handle = nullptr;
extern const unsigned char index_html_start[] asm("_binary_index_html_start");
extern const unsigned char index_html_end[] asm("_binary_index_html_end");
extern const unsigned char script_js_start[] asm("_binary_script_js_start");
extern const unsigned char script_js_end[] asm("_binary_script_js_end");
extern const unsigned char styles_css_start[] asm("_binary_styles_css_start");
extern const unsigned char styles_css_end[] asm("_binary_styles_css_end");
const unsigned char scheduleMain[] = {8, 14, 19};

static httpd_handle_t web_server = NULL;


static void do_open(){
    //gpio_set_level(LED_PIN, 0);
    gpio_set_level(GPIO_NUM_0, 1);
    gpio_set_level(GPIO_NUM_1, 0); 
    vTaskDelay(pdMS_TO_TICKS(5500)); 
    // gpio_set_level(GPIO_NUM_0, 0);
    // gpio_set_level(GPIO_NUM_1, 0);   
    // vTaskDelay(pdMS_TO_TICKS(200));          
    gpio_set_level(GPIO_NUM_0, 0);
    gpio_set_level(GPIO_NUM_1, 1);   
    vTaskDelay(pdMS_TO_TICKS(5500));      
    gpio_set_level(GPIO_NUM_0, 0);
    gpio_set_level(GPIO_NUM_1, 0);       
    //gpio_set_level(LED_PIN, 1);
}

static esp_err_t time_get_handler(httpd_req_t *req)
{
    time_t now = time(nullptr);
    struct tm timeinfo = {};
    localtime_r(&now, &timeinfo);

    char time_buffer[32];
    strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", &timeinfo);

    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, time_buffer);
}

static esp_err_t do_open_get_handler(httpd_req_t *req)
{
    time_t now = time(nullptr);
    struct tm timeinfo = {};
    localtime_r(&now, &timeinfo);

    char time_buffer[32];
    strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", &timeinfo);

    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    do_open();    
    return httpd_resp_sendstr(req, time_buffer);

}

static esp_err_t root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)index_html_start,
                           index_html_end - index_html_start);
}

static esp_err_t script_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/javascript; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)script_js_start,
                           script_js_end - script_js_start);
}

static esp_err_t styles_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/css; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)styles_css_start,
                           styles_css_end - styles_css_start);
}

static esp_err_t start_web_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    esp_err_t err = httpd_start(&web_server, &config);
    if (err != ESP_OK) {
        return err;
    }

    httpd_uri_t root = {};
    root.uri = "/";
    root.method = HTTP_GET;
    root.handler = root_get_handler;

    err = httpd_register_uri_handler(web_server, &root);
    if (err != ESP_OK) {
        return err;
    }

    httpd_uri_t script = {};
    script.uri = "/script.js";
    script.method = HTTP_GET;
    script.handler = script_get_handler;

    err = httpd_register_uri_handler(web_server, &script);
    if (err != ESP_OK) {
        return err;
    }
    
    httpd_uri_t styles = {};
    styles.uri = "/styles.css";
    styles.method = HTTP_GET;
    styles.handler = styles_get_handler;

    err = httpd_register_uri_handler(web_server, &styles);
    if (err != ESP_OK) {
        return err;
    }

    httpd_uri_t time_uri = {};
    time_uri.uri = "/time";
    time_uri.method = HTTP_GET;
    time_uri.handler = time_get_handler;

    err =  httpd_register_uri_handler(web_server, &time_uri);

    httpd_uri_t do_open_uri = {};
    do_open_uri.uri = "/do_open";
    do_open_uri.method = HTTP_GET;
    do_open_uri.handler = do_open_get_handler;
    return httpd_register_uri_handler(web_server, &do_open_uri);    
}

static void initialize_sntp()
{
    if (sntp_initialized) {
        return;
    }

    ESP_LOGI(TAG, "Запуск синхронизации точного времени");

    setenv("TZ", "UTC-4", 1);  // UTC+4
    tzset();

    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&config);

    sntp_initialized = true;

    time_t now = time(nullptr);
    struct tm timeinfo = {};
    localtime_r(&now, &timeinfo);

    char time_buffer[32];
    strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", &timeinfo);
    ESP_LOGI(TAG, "Текущее время UTC+4: %s", time_buffer);
}

static void wifi_event_handler(void *, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    }
    else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_connected = false;
        ESP_LOGW(TAG, "Wi-Fi отключен. Повторное подключение...");
        esp_wifi_connect();
    }
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        wifi_connected = true;
        ESP_LOGI(TAG, "Wi-Fi подключен");

        ip_event_got_ip_t *ip_event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Откройте http://" IPSTR "/",
                 IP2STR(&ip_event->ip_info.ip));
        ESP_ERROR_CHECK(start_web_server());

        initialize_sntp();

        time_t now = time(nullptr);
        struct tm timeinfo = {};
        localtime_r(&now, &timeinfo);

        char time_buffer[32];
        strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", &timeinfo);

        ESP_LOGI(TAG, "Точное время UTC+4: %s", time_buffer);        
    }
}

static esp_err_t initialize_nvs()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

static void connect_to_wifi()
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    //esp_netif_create_default_wifi_sta();
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();    
    ESP_ERROR_CHECK(esp_netif_set_hostname(sta_netif, "CatManger"));    

    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, nullptr));

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_config));

    wifi_config_t wifi_config = {};
    snprintf((char *)wifi_config.sta.ssid, sizeof(wifi_config.sta.ssid), "%s", "123");
    snprintf((char *)wifi_config.sta.password,
             sizeof(wifi_config.sta.password), "%s", "9277423991");

    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());


}

static esp_err_t save_schedule(const unsigned char *schedule,
                               size_t schedule_size)
{
    nvs_handle_t handle;

    esp_err_t err = nvs_open("storage", NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_blob(handle, "schedule", schedule, schedule_size);

    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }

    nvs_close(handle);
    return err;
}

static esp_err_t load_schedule(unsigned char *schedule,
                               size_t *schedule_size)
{
    nvs_handle_t handle;

    esp_err_t err = nvs_open("storage", NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_get_blob(handle, "schedule", schedule, schedule_size);

    nvs_close(handle);
    return err;
}

static void sensor_task(void *)
{
    for (;;) {
        uint32_t notification = 0;
        if (xTaskNotifyWait(0, ULONG_MAX, &notification, portMAX_DELAY) == pdTRUE) {
            vTaskDelay(pdMS_TO_TICKS(50));
            ESP_LOGI(TAG, "GPIO4 sensor level: %d", gpio_get_level(GPIO_NUM_4));
            if (gpio_get_level(GPIO_NUM_4) == 1){
                do_open();
            }        
        }
    }
}

static void IRAM_ATTR sensor_isr_handler(void *)
{
    BaseType_t higher_priority_task_woken = pdFALSE;
    if (sensor_task_handle != nullptr) {
        xTaskNotifyFromISR(sensor_task_handle, 1, eSetValueWithOverwrite, &higher_priority_task_woken);
    }
    if (higher_priority_task_woken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

static void minute_timer_callback(void *)
{
    time_t now = time(nullptr);
    struct tm timeinfo = {};
    localtime_r(&now, &timeinfo);

    char time_buffer[32];
    strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", &timeinfo);
    ESP_LOGI(TAG, "Минутное прерывание: %s", time_buffer);
    
    unsigned char loaded_schedule[sizeof(scheduleMain)];
    size_t loaded_size = sizeof(loaded_schedule);

    esp_err_t err = load_schedule(loaded_schedule, &loaded_size);

    if (err == ESP_OK) {
        // ESP_LOGI(TAG, "Расписание прочитано, размер: %u байт",
        //         static_cast<unsigned>(loaded_size));
    }
    else {
        ESP_LOGE(TAG, "Расписание отсутствует или повреждено: %s",
                esp_err_to_name(err));
    } 

    if (err == ESP_OK) {
    for (size_t i = 0; i < loaded_size; ++i) {
        // ESP_LOGI(TAG, "Расписание[%u] = %u",
        //             static_cast<unsigned>(i),
        //             static_cast<unsigned>(loaded_schedule[i]));
                  
        if (static_cast<unsigned>(loaded_schedule[i]) == timeinfo.tm_hour
                && 0 == timeinfo.tm_min 
                && (timeinfo.tm_year + 1900) > 2025
            )
            do_open();
        }
    }
    //do_open();

    if (!wifi_connected) {
        ESP_LOGW(TAG, "Проверка Wi-Fi");
        esp_wifi_connect();
    }
}

extern "C" void app_main()
{

    static const size_t schedule_size = sizeof(scheduleMain);

    ESP_ERROR_CHECK(initialize_nvs());

    esp_err_t err = save_schedule(scheduleMain, schedule_size);

    if (err == ESP_OK) {
        //ESP_LOGI(TAG, "Расписание сохранено во flash");
    }
    else {
        ESP_LOGE(TAG, "Ошибка записи расписания: %s", esp_err_to_name(err));
    }

    connect_to_wifi();

    gpio_config_t config = {};
    config.pin_bit_mask = (1ULL << LED_PIN) | (1ULL << GPIO_NUM_0) | (1ULL << GPIO_NUM_1);
    config.mode = GPIO_MODE_OUTPUT;
    gpio_config(&config);

    gpio_set_level(GPIO_NUM_0, 0);
    gpio_set_level(GPIO_NUM_1, 0);
    gpio_set_level(LED_PIN, 1);

    gpio_config_t sensor_config = {};
    sensor_config.pin_bit_mask = 1ULL << GPIO_NUM_4;
    sensor_config.mode = GPIO_MODE_INPUT;
    sensor_config.pull_up_en = GPIO_PULLUP_ENABLE;
    sensor_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    sensor_config.intr_type = GPIO_INTR_ANYEDGE;
    ESP_ERROR_CHECK(gpio_config(&sensor_config));

    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    xTaskCreate(sensor_task, "sensor_task", 4096, nullptr, 4, &sensor_task_handle);
    ESP_ERROR_CHECK(gpio_isr_handler_add(GPIO_NUM_4, sensor_isr_handler, nullptr));

    esp_timer_create_args_t timer_args = {};
    timer_args.callback = minute_timer_callback;
    timer_args.name = "minute_timer";

    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &minute_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(minute_timer, 60ULL * 1000000ULL));

    //do_open();
    
    // Переводим текущую задачу в спящий режим без остановки таймеров и Wi-Fi.
    vTaskDelay(portMAX_DELAY);
}


