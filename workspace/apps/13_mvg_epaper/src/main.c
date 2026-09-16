#include "mvg_data.h"
#include "mvg_ui.h"

#include <errno.h>
#include <lvgl.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>

static struct mvg_data departures;

static void render(void)
{
	struct mvg_view_model view = {
		.count = departures.count,
		.live = departures.live,
		.updated = departures.updated,
		.status = departures.status,
	};

	memcpy(view.departures, departures.departures, sizeof(view.departures));
	mvg_ui_render(&view);

	/* The last LVGL tile ends display blanking and starts the EPD refresh. */
	lv_refr_now(NULL);
}

int main(void)
{
	const struct device *display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	struct display_capabilities capabilities;
	int error;

	printk("\n=== Goetheplatz MVG e-paper display ===\n");
	if (!device_is_ready(display)) {
		printk("Display device not ready\n");
		return 0;
	}
	display_get_capabilities(display, &capabilities);
	printk("Display ready: %u x %u\n", capabilities.x_resolution, capabilities.y_resolution);

	mvg_data_load_demo(&departures);
	render();

	error = mvg_data_connect();
	if (error < 0) {
		if (error != -ENOENT) {
			snprintk(departures.status, sizeof(departures.status),
				 "Wi-Fi unavailable (%d)", error);
			render();
		}
		for (;;) {
			k_sleep(K_FOREVER);
		}
	}

	for (;;) {
		mvg_data_refresh(&departures);
		render();
		k_sleep(K_SECONDS(CONFIG_MVG_REFRESH_SECONDS));
	}
	return 0;
}
