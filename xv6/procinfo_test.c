
#include "types.h"
#include "stat.h"
#include "user.h"

int
main(void)
{
  int pid;

  pid = getpid();

  printf(1, "================================\n");
  printf(1, "   MEMBER 2 PROCESS INFO TEST\n");
  printf(1, "================================\n");

  printf(1, "Current Process PID: %d\n", pid);

  printf(1, "\nCalling getprocinfo syscall...\n");

  if(getprocinfo(pid) == 0){
    printf(1, "\nTEST PASSED!\n");
  } else {
    printf(1, "\nTEST FAILED!\n");
  }

  exit();
}
