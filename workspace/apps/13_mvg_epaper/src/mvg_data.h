#ifndef MVG_DATA_H_
#define MVG_DATA_H_

#include "mvg_ui.h"

struct mvg_data {
	struct mvg_departure departures[MVG_MAX_DEPARTURES];
	size_t count;
	bool live;
	char updated[16];
	char status[48];
};

void mvg_data_load_demo(struct mvg_data *data);
int mvg_data_connect(void);
int mvg_data_refresh(struct mvg_data *data);

#endif
