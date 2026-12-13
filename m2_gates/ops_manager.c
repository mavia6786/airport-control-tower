#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/types.h>
#define JOBS 3

int main()
{
char *flights[JOBS]={"FL101","FL202","FL303"};
char *tasks[JOBS]={"FUEL","BAGGAGE","BOARDING"};
char *durations[JOBS]={"3","4","2"};

pid_t pids[JOBS];

for(int i=0;i<JOBS;i++){
pids[i]=fork();
if (pids[i]<0){
perror("fork");
return 1;
}
if (pids[i]==0){
execl("./groundcrew","groundcrew",flights[i],
tasks[i],
durations[i],
(char *)NULL);
perror("exec");
_exit(1);
}
printf("[ops manager]started %s,PID %d \n",
       flights[i],pids[i]);

}
for (int i=0;i<JOBS;i++){
int status;
waitpid(pids[i],&status,0);

if(WIFEXITED(status)){
printf("[ops Manager] PID %d finished,exit code %d\n",
pids[i],
WEXITSTATUS(status));
}
}
return 0;
}
