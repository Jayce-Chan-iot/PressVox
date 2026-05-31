#ifndef LCD_UI_H
#define LCD_UI_H

#include <stdbool.h>

void lcd_ui_init(void);
void lcd_ui_update_window(const char *name);
void lcd_ui_update_tokens(int session_total, int daily_total, int daily_limit);
void lcd_ui_set_recording(bool recording);

#endif
