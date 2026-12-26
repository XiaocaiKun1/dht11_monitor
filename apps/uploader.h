#ifndef UPLOADER_H
#define UPLOADER_H

/* uploader 模块的函数声明 */


int uploader_init (void);
int uploader_connect (void);
int uploader_publish(const char* payload);
void uploader_close(void);
int uploader_reconnect(void);
int uploader_loop(void);
#endif