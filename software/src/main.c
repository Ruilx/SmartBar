#include "CH58x_common.h"
#include "app/main_loop.h"
#include "app/scene_runtime.h"
#include "bsp/nv3007.h"
#include "bsp/pb22.h"
#include "bsp/usb_cdc.h"
#include "bsp/transport/usb_cdc_ops.h"
#include "bsp/scene_store.h"
#include "core/key/key_state.h"
#include "core/key/factory_erase.h"
#include "core/transport/transport.h"
#include "core/protocol/protocol.h"

#define APP_TICK_MS 10u
#define FACTORY_ARM_WINDOW_MS 3000u

static main_loop_ctx_t g_main_loop;
static key_state_t g_key_state;
static factory_erase_t g_factory_erase;
static scene_runtime_t g_scene_runtime;

static uint8_t g_raw_pressed;
static uint8_t g_candidate_pressed;
static uint8_t g_debounced_pressed;
static uint32_t g_candidate_start_tick;
static uint32_t g_app_tick_ms;
static transport_manager_t g_transport_manager;
static usb_cdc_transport_context_t g_usb_cdc_context;

static void protocol_frame_callback(uint8_t channel,
                                    const frame_ctx_t *frame,
                                    void *context)
{
    (void)context;
    protocol_handle_frame(&g_transport_manager, channel, frame);
}

int main(void)
{
    HSECFG_Current(HSE_RCur_100);
    SetSysClock(CLK_SOURCE_PLL_60MHz);

    transport_manager_init(&g_transport_manager);
    transport_manager_set_frame_callback(&g_transport_manager,
                                         protocol_frame_callback,
                                         0);
    transport_ops_t usb_ops =
        usb_cdc_transport_make_ops(&g_usb_cdc_context);
    transport_manager_register(&g_transport_manager,
                               TRANSPORT_USB,
                               usb_ops);

    pb22_init();
    nv3007_init();
    main_loop_init(&g_main_loop);
    key_state_init(&g_key_state);
    factory_erase_init(&g_factory_erase);
    scene_runtime_init(&g_scene_runtime);

    g_raw_pressed = pb22_is_pressed();
    g_candidate_pressed = g_raw_pressed;
    g_debounced_pressed = g_raw_pressed;
    g_candidate_start_tick = 0u;
    g_app_tick_ms = 0u;

    nv3007_fill_solid(0xF800);
    DelayMs(500);
    nv3007_fill_solid(0x07E0);
    DelayMs(500);
    nv3007_fill_solid(0x001F);

    scene_store_try_load_demo();
    DelayMs(500);
    nv3007_fill_solid(0xFFFF);
    DelayMs(500);
    nv3007_fill_solid(0x001F);

    while (1) {
        DelayMs(APP_TICK_MS);
        g_app_tick_ms = (uint32_t)(g_app_tick_ms + APP_TICK_MS);
        main_loop_step(&g_main_loop, g_app_tick_ms);
        transport_manager_poll(&g_transport_manager);

        g_raw_pressed = pb22_is_pressed();
        if (g_raw_pressed != g_candidate_pressed) {
            g_candidate_pressed = g_raw_pressed;
            g_candidate_start_tick = g_app_tick_ms;
        } else if ((uint32_t)(g_app_tick_ms - g_candidate_start_tick) >=
                   KEY_DEBOUNCE_MS &&
                   g_debounced_pressed != g_candidate_pressed) {
            g_debounced_pressed = g_candidate_pressed;

            if (g_app_tick_ms <= FACTORY_ARM_WINDOW_MS &&
                g_debounced_pressed &&
                g_factory_erase.phase == FACTORY_PHASE_IDLE) {
                factory_erase_enter(&g_factory_erase, g_app_tick_ms);
            }
        }

        if (g_factory_erase.phase == FACTORY_PHASE_WAIT_RELEASE ||
            g_factory_erase.phase == FACTORY_PHASE_WAIT_SECOND ||
            g_factory_erase.phase == FACTORY_PHASE_CONFIRM ||
            g_factory_erase.phase == FACTORY_PHASE_CONFIRMED) {
            factory_erase_poll(&g_factory_erase,
                               g_debounced_pressed,
                               g_app_tick_ms);
            continue;
        }

        key_event_t event =
            key_state_poll(&g_key_state,
                           g_debounced_pressed,
                           g_app_tick_ms);
        if (event == KEY_EVENT_CLICK) {
            nv3007_fill_solid(0x07E0);
        } else if (event == KEY_EVENT_DOUBLE) {
            nv3007_fill_solid(0xFBE0);
        } else if (event == KEY_EVENT_LONG) {
            nv3007_fill_solid(0xFFFF);
        } else if (event == KEY_EVENT_POWER_HOLD) {
            nv3007_fill_solid(0x001F);
        }
    }
}
