// prio_test: Member 1 xv6 test for the setpriority() system call.
//
// Forks three CPU-bound children with level 2 (low), 5 (medium) and 9 (high),
// all doing the same amount of work. The scheduler always runs the RUNNABLE
// process with the highest level, so the children finish high, medium, low.
//
// With one CPU the order is exactly high, medium, low:   make qemu CPUS=1
// With two CPUs high and medium run side by side, so only "low finishes last"
// is certain; the program says which of the two checks passed.
#include "types.h"
#include "stat.h"
#include "user.h"

#define WORK 6000000

static void
busy(void)
{
  volatile int x = 0;
  int i;

  for(i = 0; i < WORK; i++)
    x = x + i % 7;
}

int
main(void)
{
  int levels[3] = {2, 5, 9};
  char *names[3] = {"low", "medium", "high"};
  int pids[3], order[3];
  int i, j, pid;

  printf(1, "prio_test: 3 busy children, levels 2 / 5 / 9\n");
  for(i = 0; i < 3; i++){
    pid = fork();
    if(pid < 0){
      printf(1, "prio_test: fork failed\n");
      exit();
    }
    if(pid == 0){
      if(setpriority(0, levels[i]) < 0){
        printf(1, "prio_test: setpriority failed\n");
        exit();
      }
      busy();
      exit();
    }
    pids[i] = pid;
  }

  // bad arguments must be refused
  if(setpriority(getpid(), 99) != -1 || setpriority(9999, 3) != -1)
    printf(1, "prio_test: bad argument NOT refused\n");
  else
    printf(1, "prio_test: bad level / unknown pid refused (-1)\n");

  for(i = 0; i < 3; i++){
    pid = wait();
    order[i] = -1;
    for(j = 0; j < 3; j++)
      if(pids[j] == pid)
        order[i] = j;
  }

  printf(1, "prio_test: finish order  1st=%s  2nd=%s  3rd=%s\n",
         names[order[0]], names[order[1]], names[order[2]]);
  if(order[0] == 2 && order[1] == 1 && order[2] == 0)
    printf(1, "prio_test: PASS (strict order high, medium, low)\n");
  else if(order[2] == 0)
    printf(1, "prio_test: PASS (low level finished last; high and medium shared the CPUs)\n");
  else
    printf(1, "prio_test: FAIL (the low level did not finish last)\n");
  exit();
}
