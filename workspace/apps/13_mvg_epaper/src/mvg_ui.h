#ifndef MVG_UI_H_
#define MVG_UI_H_

#include <stdbool.h>
#include <stddef.h>

#define MVG_MAX_DEPARTURES 6

struct mvg_departure {
	char line[8];
	char destination[48];
	char departure_time[6];
	int minutes;
	int delay_minutes;
	bool realtime;
	bool cancelled;
};

struct mvg_view_model {
	struct mvg_departure departures[MVG_MAX_DEPARTURES];
	size_t count;
	bool live;
	const char *updated;
	const char *status;
};

void mvg_ui_render(const struct mvg_view_model *model);

#endif
