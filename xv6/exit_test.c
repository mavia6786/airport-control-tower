#include "types.h"
#include "stat.h"
#include "user.h"
int
main(void)
{
  int pids[3];
  int i, life, ok = 1;
  for(i = 0; i < 3; i++){
    int pid = fork();
    if(pid < 0){
      printf(1, "exit_test: fork failed\n");
      exit();
    }
    if(pid == 0){
      sleep(10 * (i + 1));
      exit();
    }
    pids[i] = pid;
  }
  life = getexittime(pids[2]);
  printf(1, "running child pid %d: getexittime = %d (expect -1)\n", pids[2], life);
  if(life != -1)
    ok = 0;
  sleep(50);
  for(i = 0; i < 3; i++){
    life = getexittime(pids[i]);
    printf(1, "child %d pid %d: lifetime = %d ticks (expect about %d)\n", i, pids[i], life, 10 * (i + 1));
    if(life < 10 * (i + 1) || life > 10 * (i + 1) + 15)
      ok = 0;
  }
  for(i = 0; i < 3; i++)
    wait();
  life = getexittime(pids[0]);
  printf(1, "after wait pid %d: getexittime = %d (expect -1)\n", pids[0], life);
  if(life != -1)
    ok = 0;
  printf(1, "exit_test: %s\n", ok ? "PASSED" : "FAILED");
  exit();
}
