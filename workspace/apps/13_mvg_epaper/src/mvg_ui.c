#include "mvg_ui.h"

#include <lvgl.h>
#include <stdio.h>
#include <zephyr/kernel.h>

#define SCREEN_WIDTH 240
#define MARGIN       8
#define ROW_TOP      60
#define ROW_HEIGHT   52

static lv_obj_t *make_box(lv_obj_t *parent, int x, int y, int width, int height, bool inverted,
			  int radius)
{
	lv_obj_t *box = lv_obj_create(parent);

	lv_obj_remove_style_all(box);
	lv_obj_set_pos(box, x, y);
	lv_obj_set_size(box, width, height);
	lv_obj_set_style_bg_color(box, inverted ? lv_color_black() : lv_color_white(), 0);
	lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
	lv_obj_set_style_border_color(box, lv_color_black(), 0);
	lv_obj_set_style_border_width(box, inverted ? 0 : 1, 0);
	lv_obj_set_style_radius(box, radius, 0);
	lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
	return box;
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, const lv_font_t *font, int x, int y,
			    int width, bool inverted)
{
	lv_obj_t *label = lv_label_create(parent);

	lv_label_set_text(label, text);
	lv_obj_set_style_text_font(label, font, 0);
	lv_obj_set_style_text_color(label, inverted ? lv_color_white() : lv_color_black(), 0);
	lv_obj_set_pos(label, x, y);
	if (width > 0) {
		lv_obj_set_size(label, width, font->line_height);
		lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	}
	return label;
}

static void make_rule(lv_obj_t *parent, int y, int thickness)
{
	lv_obj_t *rule = lv_obj_create(parent);

	lv_obj_remove_style_all(rule);
	lv_obj_set_pos(rule, MARGIN, y);
	lv_obj_set_size(rule, SCREEN_WIDTH - 2 * MARGIN, thickness);
	lv_obj_set_style_bg_color(rule, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
}

static void draw_departure(lv_obj_t *screen, const struct mvg_departure *departure, size_t index)
{
	const int y = ROW_TOP + (int)index * ROW_HEIGHT;
	char due[12];
	char detail[32];
	lv_obj_t *badge;
	lv_obj_t *line;
	lv_obj_t *due_label;
	const char *destination;

	badge = make_box(screen, MARGIN, y + 5, 36, 25, true, 4);
	line = make_label(badge, departure->line, &lv_font_montserrat_14, 0, 5, 36, true);
	lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_CENTER, 0);

	destination = departure->cancelled ? "CANCELLED" : departure->destination;
	make_label(screen, destination, &lv_font_montserrat_14, 51, y + 2, 112, false);

	if (departure->cancelled) {
		snprintk(due, sizeof(due), "--");
	} else if (departure->minutes <= 0) {
		snprintk(due, sizeof(due), "now");
	} else {
		snprintk(due, sizeof(due), "%dm", departure->minutes);
	}
	due_label = make_label(screen, due, &lv_font_montserrat_20, 166, y, 66, false);
	lv_obj_set_style_text_align(due_label, LV_TEXT_ALIGN_RIGHT, 0);

	if (departure->cancelled) {
		snprintk(detail, sizeof(detail), "%s  cancelled", departure->departure_time);
	} else if (departure->delay_minutes > 0) {
		snprintk(detail, sizeof(detail), "%s  +%d min", departure->departure_time,
			 departure->delay_minutes);
	} else if (departure->delay_minutes < 0) {
		snprintk(detail, sizeof(detail), "%s  %d min", departure->departure_time,
			 departure->delay_minutes);
	} else {
		snprintk(detail, sizeof(detail), "%s  %s", departure->departure_time,
			 departure->realtime ? "on time" : "planned");
	}
	make_label(screen, detail, &lv_font_montserrat_14, 51, y + 27, 181, false);
	make_rule(screen, y + ROW_HEIGHT - 1, 1);
}

void mvg_ui_render(const struct mvg_view_model *model)
{
	lv_obj_t *screen = lv_scr_act();
	lv_obj_t *mode_label;
	lv_obj_t *updated_label;
	lv_obj_t *source;
	char mode[16];
	char updated[24];

	lv_obj_clean(screen);
	lv_obj_remove_style_all(screen);
	lv_obj_set_style_bg_color(screen, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
	lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

	make_label(screen, "GOETHEPLATZ", &lv_font_montserrat_20, MARGIN, 7, 164, false);
	snprintk(mode, sizeof(mode), "%s", model->live ? "LIVE" : "DEMO");
	mode_label = make_label(screen, mode, &lv_font_montserrat_14, 180, 11, 52, false);
	lv_obj_set_style_text_align(mode_label, LV_TEXT_ALIGN_RIGHT, 0);

	make_label(screen, "U-BAHN & BUS", &lv_font_montserrat_14, MARGIN, 35, 128, false);
	snprintk(updated, sizeof(updated), "%s", model->updated);
	updated_label = make_label(screen, updated, &lv_font_montserrat_14, 137, 35, 95, false);
	lv_obj_set_style_text_align(updated_label, LV_TEXT_ALIGN_RIGHT, 0);
	make_rule(screen, 56, 2);

	if (model->count == 0) {
		make_label(screen, "Departures unavailable", &lv_font_montserrat_14, MARGIN, 76,
			   SCREEN_WIDTH - 2 * MARGIN, false);
	} else {
		size_t count =
			model->count < MVG_MAX_DEPARTURES ? model->count : MVG_MAX_DEPARTURES;

		for (size_t index = 0; index < count; ++index) {
			draw_departure(screen, &model->departures[index], index);
		}
	}

	make_label(screen, "Data: MVG", &lv_font_montserrat_14, MARGIN, 379, 90, false);
	source = make_label(screen, "mvg.de", &lv_font_montserrat_14, 150, 379, 82, false);
	lv_obj_set_style_text_align(source, LV_TEXT_ALIGN_RIGHT, 0);
	make_label(screen, model->status, &lv_font_montserrat_14, MARGIN, 398,
		   SCREEN_WIDTH - 2 * MARGIN, false);
}
