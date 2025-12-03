#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <signal.h>
#include <math.h>
#include <sys/wait.h>

/*
Author: Sam Willard
Date: November 14th, 2025
Description: The program below is a simple command line Unix shell developed in C. It 
			 allows the user to execute built-in commands such as exit, cd, and status
			 as well as execute non-built in commands using forked processes and execvp().
			 It handles signals differently according to the type of process, i.e. whether or not
			 it is in the foreground or background.
*/


volatile sig_atomic_t mode = 0; //This is the global foreground mode variable, a volatile sig_atomic_t variable that is uninterruptible and changed frequently, which the compiler knows.

void SIGTSTP_handler(int sig){
	mode = !mode;
	if(mode == 0){
		const char* message = "\nForeground Mode Turned OFF\n";
		write(STDOUT_FILENO, message, 28); //Use write() because it is reentrant, unlike printf()
	}
	else{
		const char* message = "\nForeground Mode Turned ON\n";
		write(STDOUT_FILENO, message, 27);
	}
}

void double_array(int** array, int* array_size) { //Doubles the size of the array in case you run out of space
    int new_size = *array_size * 2;
    int* new_array = malloc(new_size * sizeof(int));

    for (int i = 0; i < *array_size; i++) {
        new_array[i] = (*array)[i];
    }

    for (int i = *array_size; i < new_size; i++) {
        new_array[i] = -1;
    }

    free(*array);
    *array = new_array;
    *array_size = new_size;
}

void replace_pid(char** line_ptr){ //Replaces $$ with the PID 
	int break_point = -1;
	char* line = *line_ptr;

	for(int i = 0; i < strlen(line) - 1; i++){
		if(line[i] == '$' && line[i+1] == '$'){
			break_point = i;
			break;
		}
	}

	if(break_point != -1){
		int len = strlen(line);

		char* first_half = (char*)malloc(sizeof(char) * (break_point + 1));
		strncpy(first_half, line, break_point);
		first_half[break_point] = '\0';

		char* second_half = (char*)malloc(sizeof(char) * (len - (break_point + 2) + 1));
		strcpy(second_half, line + break_point + 2);

		char pid[16];
		sprintf(pid, "%d", getpid());

		int new_len = (strlen(first_half) + strlen(second_half) + strlen(pid) + 1);
		char* new_line = (char*)malloc(sizeof(char) * new_len);
		new_line[0] = '\0';

		strcat(new_line, first_half);
		strcat(new_line, pid);
		strcat(new_line, second_half);

		free(first_half);
		free(second_half);
		free(line);

		*line_ptr = new_line;

		replace_pid(line_ptr);
	}
}

int main() {
	struct sigaction action;
	action.sa_handler = SIGTSTP_handler; //The custom function above
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_RESTART;

	struct sigaction ignore = {0};
	ignore.sa_handler = SIG_IGN;

	struct sigaction interrupt = {0};
	interrupt.sa_handler = SIG_DFL;

	sigaction(SIGINT, &ignore, NULL); // Ignores SIGINT using ignore struct sigaction
	sigaction(SIGTSTP, &action, NULL); // SIGTSTP now switches foreground mode, using the function above
	

	int exit_status = -1;
	int status_display = 0;
	int code_to_use = 0;

	int pid_array_size = 10;
	int* pid_array = malloc(pid_array_size * sizeof(int));
	for(int i = 0; i < pid_array_size; i++){
		pid_array[i] = -1;
	}

	while(1){
		//LOOP THROUGH PID ARRAY AND WAIT ON WNOHANG
		for(int i = 0; i < pid_array_size; i++){
			if(pid_array[i] != -1){
				pid_t pid = pid_array[i];
				int status;
				pid_t result = waitpid(pid, &status, WNOHANG); //Checks if child is done, WNOHANG makes it so it doesnt wait on it
				if(result == 0){
					// child is still running
					continue;
				}
				else{
					if (WIFEXITED(status)) {
						printf("background pid %d is done: exit value %d\n", pid, WEXITSTATUS(status));
						pid_array[i] = -1;
					}
					else if(WIFSIGNALED(status)){
						printf("background pid %d is done: terminated by signal %d\n", pid, WTERMSIG(status));
						pid_array[i] = -1;
					}
				}
			}
		}


		printf(":");
		fflush(stdout);

		char *line = NULL;
    	size_t size = 0;
    	ssize_t bytes_read;

		bytes_read = getline(&line, &size, stdin);

		if (bytes_read > 0 && line[bytes_read - 1] == '\n') {
			line[bytes_read - 1] = '\0';
		}

		if(strstr(line, "#") != NULL){
			free(line);
			continue;
		}
		if(strstr(line, "$$") != NULL){
			replace_pid(&line);
		}

		//Tokenize line
		char* saveptr = NULL;
		char* command = strtok_r(line, " ", &saveptr);

		if (command == NULL) {
    		free(line);
    		continue;
		}

		//printf("%s", command);

		command[strcspn(command, "\r\n ")] = '\0';

		if(strcmp(command, "exit") == 0){
			free(line);
			kill(0, SIGKILL);
		}
		else if(strcmp(command, "cd") == 0){
			char* path = strtok_r(NULL, " ", &saveptr);
    		if (path == NULL || strcmp(path, "") == 0) {
        		chdir(getenv("HOME"));
    		} 
			else {
        		chdir(path);
    		}

			free(line);
			continue;
		}
		else if(strcmp(command, "status") == 0){
			//STATUS CODE HERE
			if(exit_status != -1){
				if(code_to_use == 0){
					printf("exit status %d\n", WEXITSTATUS(exit_status));
				}
				else{
					printf("terminated by signal %d\n", WTERMSIG(exit_status));
				}
			}
			else{
				printf("exit status 0\n");
			}

			free(line);
			continue;
		}

		//Check for all the args, then check for < and > and the args after them, then check for &
		char* args[21];
		args[0] = command;
		char* trv = strtok_r(NULL, " ", &saveptr);
		int counter = 1;
		while(trv != NULL && strcmp(trv, "<") != 0 && strcmp(trv, ">") != 0 && strcmp(trv, "&") != 0){
			if(counter >= 20) break;
			args[counter] = trv;
			counter++;
			trv = strtok_r(NULL, " ", &saveptr);
		}
		args[counter] = NULL;

		char* re_in = NULL;
		if(trv != NULL && strcmp(trv, "<") == 0){
			trv = strtok_r(NULL, " ", &saveptr);
			re_in = trv;
			trv = strtok_r(NULL, " ", &saveptr);
		}

		char* re_out = NULL;
		if(trv != NULL && strcmp(trv, ">") == 0){
			trv = strtok_r(NULL, " ", &saveptr);
			re_out = trv;
			trv = strtok_r(NULL, " ", &saveptr);
		}

		int background = 0;
		if(trv != NULL && strncmp(trv, "&", 1) == 0){
			background = 1;
		}

		pid_t fork_result = fork(); //Create the child process

		if(fork_result == 0){
			//Child
			if(background == 0 || mode == 1){ //Check if in foreground or background
				sigaction(SIGINT, &interrupt, NULL); //If foreground, don't ignore SIGINT
			}
			sigaction(SIGTSTP, &ignore, NULL); //Ignore SIGTSTP

			// Redirect Input and Output
			if(re_in != NULL){
				int in_file = open(re_in, O_RDONLY); //Open the Input File, RDONLY as it's not meant to be changed
				if(in_file == -1 && (background == 0 || mode == 1)){
					fprintf(stderr, "cannot open %s for input\n", re_in);
					exit(1);
				} 
				else if (in_file != -1) {
					dup2(in_file, STDIN_FILENO);
					close(in_file);
				}
			}
			else if(re_in == NULL && background == 1){
				int dump = open("/dev/null", O_RDONLY); //If not specified, redirect to /dev/null
				if(dump == -1) {
					exit(1);
				}
				dup2(dump, STDIN_FILENO);
				close(dump);
			}

			if(re_out != NULL){
				int out_file = open(re_out, O_WRONLY | O_CREAT, 0644); //Open the Output File, WRONLY and CREAT as it is meant to be changed
				dup2(out_file, STDOUT_FILENO);
				close(out_file);
			}
			else if(re_out == NULL && background == 1){
				int dump = open("/dev/null", O_WRONLY); //If not specified, redirect to /dev/null
				if(dump == -1) {
					exit(1);
				}
				dup2(dump, STDOUT_FILENO);
				close(dump);
			}

			//Exec()
			if(execvp(command, args) == -1 && (background == 0 || mode == 1)){
				printf("%s, command not found\n", command); //Print command error.
				exit(1);
			}

			//Terminate/Exit
			exit(0);
		}
		else{
			//Parent
			if(background == 0 || mode == 1){
				waitpid(fork_result, &exit_status, 0);//Wait on foreground process
				if (WIFEXITED(exit_status)) {
					status_display = WEXITSTATUS(exit_status); //Change status to the new exit code
					code_to_use = 0;
				}
				else if(WIFSIGNALED(exit_status)){
					status_display = WTERMSIG(exit_status);
					printf("terminated by signal %d\n", status_display); //Change status to the new signal code
					code_to_use = 1;
				}
			}
			else{
				printf("background pid is %d\n", fork_result); //Print background process PID
				int was_placed = 0;
				for(int i = 0; i < pid_array_size; i++){ //Code below stores the background PID in an array for later checking
					if(pid_array[i] == -1){
						pid_array[i] = fork_result;
						was_placed = 1;
						break;
					}
				}
				if(was_placed == 0){
					double_array(&pid_array, &pid_array_size);
					for(int i = 0; i < pid_array_size; i++){
						if(pid_array[i] == -1){
							pid_array[i] = fork_result;
							break;
						}
					}
				}
			}
		} 
		free(line);
	}
	
}
