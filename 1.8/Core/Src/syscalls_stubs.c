#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include "usart.h"

int _close(int file)
{
  (void)file;
  return -1;
}

int _fstat(int file, struct stat *st)
{
  (void)file;
  if (st != NULL)
  {
    st->st_mode = S_IFCHR;
  }
  return 0;
}

int _isatty(int file)
{
  (void)file;
  return 1;
}

int _lseek(int file, int ptr, int dir)
{
  (void)file;
  (void)ptr;
  (void)dir;
  return 0;
}

int _read(int file, char *ptr, int len)
{
  (void)file;
  (void)ptr;
  (void)len;
  errno = EIO;
  return -1;
}

int _write(int file, char *ptr, int len)
{
  (void)file;
  if ((ptr != NULL) && (len > 0) && (huart1.Instance == USART1))
  {
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)ptr, (uint16_t)len, 1000U);
  }
  return len;
}
