#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/projdefs.h"
#include "freertos/task.h"
#include "stdint.h"

#include "hal/gpio_types.h"
#include "sx1262_driver.h"

#define PIN_SCK 7  // GPIO 7, xiao d8
#define PIN_MISO 8 // GPIO 8, xiao d9
#define PIN_MOSI 9 // GPIO 9, xiao d10
#define PIN_NSS 41 // radio chip select
#define RF_SW 38   // RF switch. sx1262 is half duplex. helps the internal circuit be set to tx or rx with the same antenna
#define DIO1_PIN_ACCESS 39

// great website I found: https://www.haraldkreuzer.net/en/news/LoRa-with-the-ESP32-and-Semtech-SX1262

// TODO:
/*
- quickly switch configurations. create more abstractions. make this a decent little liberary. 
- more range testing with different configurations.
- ping-pong. 1 starts as tx, the other rx. when recv'd, calibrate to tx and send, revert to rx.
- my custom packet design - do this on my own
*/

#define ROLE_TX 0

spi_device_handle_t radio;

static void print_bin8(uint8_t x)
{
    for (int i = 7; i >= 0; i--)
    {
        printf("%d", (x >> i) & 1);
        if (i == 4)
        {
            printf(" ");
        }
    }
}

static void get_status_byte(uint8_t x)
{
}

static void gpio_init(void)
{
    gpio_set_direction(PIN_RESET, GPIO_MODE_OUTPUT);
    gpio_set_direction(PIN_BUSY, GPIO_MODE_INPUT);
    gpio_set_direction(RF_SW, GPIO_MODE_OUTPUT);
}

static QueueHandle_t recv_packet_queue;

static void IRAM_ATTR recv_packet_isr(void *arg)
{
    uint8_t pin = (uint8_t)(uintptr_t)arg;
    BaseType_t woke = pdFALSE;
    xQueueSendFromISR(recv_packet_queue, &pin, &woke);
    portYIELD_FROM_ISR(woke);
}

void packet_recv_task(void *arg)
{
    uint8_t pin;

    for (;;)
    {
        if (xQueueReceive(recv_packet_queue, &pin, portMAX_DELAY))
        {
            uint16_t rx_irq_status = 0;
            do
            {
                ESP_ERROR_CHECK(sx1262_cmd_get_irq_status(radio, &rx_irq_status));

                if ((rx_irq_status & (IRQ_RX_DONE | IRQ_CRC_ERR)) == IRQ_RX_DONE)
                {
                    // good packet, do something with it.

                    uint8_t packet_status[5];
                    ESP_ERROR_CHECK(sx1262_cmd_get_packet_status(radio, packet_status));
                    int8_t rssi_pkt_actual_dbm = -(packet_status[2]) / 2;
                    int8_t snr_pkt_actual_db = (int8_t)packet_status[3] / 4;
                    int8_t signal_rssi_pkt_actual_db = (-packet_status[4]) / 2;

                    // ! packet data is written to the buffer even when CRC fails
                    uint8_t rx_buffer_status[3];
                    ESP_ERROR_CHECK(sx1262_cmd_get_rx_buffer_status(radio, rx_buffer_status));

                    uint8_t start_offset = rx_buffer_status[2];
                    uint8_t rx_payload_length = rx_buffer_status[1];
                    uint8_t data[rx_payload_length]; // I once set this to 255, and it came back full of junk data.
                    ESP_ERROR_CHECK(sx1262_cmd_read_buffer(radio, start_offset, data, rx_payload_length));

                    // I am going to copy this data as csv and graph it.
                    // passing in the start time
                    float elapsed_seconds = (esp_timer_get_time() - (int64_t)(uintptr_t)arg) / 1000000.0;
                    printf("%.0f,", elapsed_seconds);

                    printf("%d,", rssi_pkt_actual_dbm);
                    printf("%d,", snr_pkt_actual_db);
                    printf("%d\n", signal_rssi_pkt_actual_db);

                    ESP_ERROR_CHECK(sx1262_cmd_clear_irq_status(radio, rx_irq_status));
                }
                else if ((rx_irq_status & (IRQ_RX_DONE | IRQ_CRC_ERR)) == ((IRQ_RX_DONE | IRQ_CRC_ERR)))
                {
                    // bad packet, drop it
                    printf("Got a bad packet");
                    ESP_ERROR_CHECK(sx1262_cmd_clear_irq_status(radio, rx_irq_status));
                }
                else
                {
                    // printf("Other irq status: 0x%04X", rx_irq_status);
                    ESP_ERROR_CHECK(sx1262_cmd_clear_irq_status(radio, rx_irq_status));
                }
            } while (rx_irq_status != 0);
        }
    }
}

void app_main(void)
{
    spi_bus_config_t bus = {
        .sclk_io_num = PIN_SCK,
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = PIN_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = 1 * 1000 * 1000, // 1 mhz
        .mode = 0,                         // CPOL, CPHA
        .spics_io_num = PIN_NSS,
        .queue_size = 1};

    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &radio));

    gpio_config_t dio1 = {
        .pin_bit_mask = 1ULL << DIO1_PIN_ACCESS,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };

    ESP_ERROR_CHECK(gpio_config(&dio1));

    gpio_init();

    gpio_set_level(PIN_RESET, 1); // reset off. high makes it go off, since NRESET is active-low

    vTaskDelay(pdMS_TO_TICKS(10));
    printf("BUSY pin level on sx1262: %d\n", gpio_get_level(PIN_BUSY));

    gpio_set_level(PIN_RESET, 0); // reset line on
    // vTaskDelay(pdMS_TO_TICKS(2));
    esp_rom_delay_us(200);
    gpio_set_level(PIN_RESET, 1); // reset line off
    // int64_t t0 = esp_timer_get_time();

    // while (gpio_get_level(PIN_BUSY) != 0) { // wait..
    // }
    // int64_t elapsed = esp_timer_get_time() - t0;
    ESP_ERROR_CHECK(radio_wait_ready(10000));

    sx1262_cmd_get_device_errors(radio);
    sx1262_cmd_clear_device_errors(radio);

    uint8_t tcxo_voltage = 0x02; // 1.8v, table 13-35
    sx1262_cmd_set_dio3_as_tcxo_ctrl(radio, tcxo_voltage);

    sx1262_cmd_calibrate(radio);

    sx1262_cmd_get_device_errors(radio);

    uint8_t read_register_rx[2]; // read 2 bytes

    uint16_t sync_word_addr_start = 0x0740; // reading the sync word
    sx1262_cmd_read_register(radio, sync_word_addr_start, read_register_rx, sizeof(read_register_rx));

    sx1262_cmd_get_device_errors(radio);

    sx1262_cmd_set_packet_type(radio, 0x01); // I hardcoded this to always set to LoRa

    uint64_t frequency_mhz = 915; // * 1000 * 1000;
    sx1262_cmd_set_rf_frequency(radio, frequency_mhz);

    sx1262_cmd_get_device_errors(radio);

    sx1262_cmd_calibrate_image(radio);

    uint8_t paDutyCycle = 0x02;
    uint8_t hpMax = 0x02;
    sx1262_cmd_pa_config(radio, paDutyCycle, hpMax);

    sx1262_cmd_get_status(radio);

    sx1262_cmd_get_device_errors(radio);

    if (ROLE_TX == 1)
    {
        uint8_t power = 0x00;
        uint8_t rampTime = 0x04;
        sx1262_cmd_set_tx_params(radio, power, rampTime);

        sx1262_cmd_get_device_errors(radio);

        // SF: 7 (short airtime, quick feedback)
        // BW: 125 khz
        // CR: 4/5 (good starting point)
        // LDRO: off for now
        uint8_t spread_factor = 0x09;
        uint8_t bandwidth = 0x04;
        uint8_t coding_rate = 0x01;
        uint8_t low_data_rate_optimize_enabled = 0x00;

        sx1262_cmd_set_modulation_params(radio, spread_factor, bandwidth, coding_rate, low_data_rate_optimize_enabled);

        char *msg = "hello world!";
        uint16_t preamble_length = 12;        // default repeating pattern at start of every packet. minimum recommended for sf5/6.
        uint8_t header_type = 0x00;           // explicit, because we have variable length packets that we send on lora
        uint8_t payload_length = strlen(msg); //! payload length must actually equal the length of the string you send.
        uint8_t crc_type = 0x1;               // on. adds 16-bit checksum to each packet to watch out for corrupted bytes
        uint8_t invert_iq = 0x00;             // standard. makes signal only readable by receivers that are also set to standard.

        sx1262_cmd_set_packet_params(radio, preamble_length, header_type, payload_length, crc_type, invert_iq);

        sx1262_cmd_set_dio2_as_rf_switch_ctrl(radio);

        ESP_ERROR_CHECK(sx1262_cmd_set_buffer_base_address(radio, 0x00, 0x00));

        ESP_ERROR_CHECK(sx1262_cmd_write_buffer(radio, 0, (uint8_t *)msg, strlen(msg)));

        ESP_ERROR_CHECK(sx1262_cmd_clear_irq_status(radio, IRQ_ALL));

        // dio2 and dio3 are being used
        ESP_ERROR_CHECK(sx1262_cmd_set_dio_irq_params(radio, IRQ_ALL, (IRQ_TX_DONE | IRQ_CRC_ERR), 0, 0));
        // I am okay with recording all IRQs. but raising dio1 on all of them is problematic.

        ESP_ERROR_CHECK(sx1262_cmd_set_standby(radio, 1)); // start up the TCXO Crystal
        // sx1262_cmd_set_dio3_as_tcxo_ctrl doesn't actually power up TCXO, just configures it for when we need it
        // it takes 5ms to power up
        // I had this command higher up in this file and after running another command it stopped using TCXO.

        while (1)
        {
            sx1262_cmd_clear_irq_status(radio, IRQ_ALL);
            // for testing, will continuously transmit

            gpio_set_level(RF_SW, 0);
            ESP_ERROR_CHECK(sx1262_cmd_set_tx(radio, 300));

            int64_t t0 = esp_timer_get_time();
            uint16_t irq_status = 0;
            while (irq_status == 0)
            {
                // loop breaks when irq status is no longer zero, meaning something happened.
                ESP_ERROR_CHECK(sx1262_cmd_get_irq_status(radio, &irq_status));
                // printf("IRQ STATUS CHANGED: 0x%X\n", irq_status);
            }

            int64_t elapsed = esp_timer_get_time() - t0;
            printf("Tx Transmission time was: %lldus\n", elapsed);
            vTaskDelay(pdMS_TO_TICKS(1000)); // 1s
        }
    }
    else // rx
    {
        uint32_t rx_begin = esp_timer_get_time();

        sx1262_cmd_set_dio2_as_rf_switch_ctrl(radio);

        ESP_ERROR_CHECK(sx1262_cmd_set_buffer_base_address(radio, 0x00, 0x00));

        // SF: 7 (short airtime, quick feedback)
        // BW: 125 khz
        // CR: 4/5 (good starting point)
        // LDRO: off for now
        uint8_t spread_factor = 0x09;
        uint8_t bandwidth = 0x04;
        uint8_t coding_rate = 0x01;
        uint8_t low_data_rate_optimize_enabled = 0x00;

        sx1262_cmd_set_modulation_params(radio, spread_factor, bandwidth, coding_rate, low_data_rate_optimize_enabled);

        // same as tx
        uint16_t preamble_length = 12; // default repeating pattern at start of every packet. minimum recommended for sf5/6.
        uint8_t header_type = 0x00;    // explicit, because we have variable length packets that we send on lora
        uint8_t payload_length = 255;  //! for rx, the payload length is the max packet size to accept.
        uint8_t crc_type = 0x1;        // on. adds 16-bit checksum to each packet to watch out for corrupted bytes
        uint8_t invert_iq = 0x00;      // standard. makes signal only readable by receivers that are also set to standard.

        sx1262_cmd_set_packet_params(radio, preamble_length, header_type, payload_length, crc_type, invert_iq);

        ESP_ERROR_CHECK(sx1262_cmd_set_dio_irq_params(radio, IRQ_ALL, (IRQ_RX_DONE | IRQ_CRC_ERR), 0, 0));

        // flip RF switch
        gpio_set_level(RF_SW, 1);
        
        uint32_t continous_mode = 0xFFFFFF;
        ESP_ERROR_CHECK(sx1262_cmd_set_rx(radio, continous_mode));

        // initial noise check
        int8_t rssi_inst;
        ESP_ERROR_CHECK(sx1262_cmd_get_rssi_inst(radio, &rssi_inst));
        printf("Initial rssi: %d\n", rssi_inst);
        vTaskDelay(pdMS_TO_TICKS(500));
        ESP_ERROR_CHECK(sx1262_cmd_get_rssi_inst(radio, &rssi_inst));
        printf("Initial rssi 2: %d\n", rssi_inst);
        vTaskDelay(pdMS_TO_TICKS(500));
        ESP_ERROR_CHECK(sx1262_cmd_get_rssi_inst(radio, &rssi_inst));
        printf("Initial rssi 3: %d\n", rssi_inst);

        recv_packet_queue = xQueueCreate(10, sizeof(uint8_t));
        xTaskCreate(packet_recv_task, "packets", 4096, (void *)rx_begin, 10, NULL);

        ESP_ERROR_CHECK(gpio_install_isr_service(0));
        ESP_ERROR_CHECK(gpio_isr_handler_add(DIO1_PIN_ACCESS, recv_packet_isr, (void *)DIO1_PIN_ACCESS));
    }
}
