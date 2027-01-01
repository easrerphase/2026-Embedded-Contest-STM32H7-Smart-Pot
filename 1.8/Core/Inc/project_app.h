#ifndef __PROJECT_APP_H
#define __PROJECT_APP_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 工程应用层统一入口。
 * main.c 只负责底层启动，业务初始化和主循环都放在这里，
 * 以减少 CubeMX 重新生成时对业务代码的影响。
 */
void ProjectApp_Run(void);

#ifdef __cplusplus
}
#endif

#endif
