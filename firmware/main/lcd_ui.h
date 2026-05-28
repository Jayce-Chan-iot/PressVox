#ifndef LCD_UI_H
#define LCD_UI_H

void lcd_ui_init(void);
void lcd_ui_update_window(const char *name);
void lcd_ui_update_tokens(int session_total, int daily_total, int daily_limit);

#endif
