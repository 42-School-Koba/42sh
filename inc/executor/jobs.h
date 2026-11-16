#pragma once

#pragma region "Includes"

	#include <sys/types.h>
	#include <termios.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		typedef enum e_process_state {
			PROCESS_RUNNING,
			PROCESS_STOPPED,
			PROCESS_DONE
		} t_process_state;

		// Formatos de la lista de trabajos, como los JLIST_* de bash
		typedef enum e_job_format {
			JOB_FORMAT_STANDARD,		// [1]+  Running                 sleep 9 &
			JOB_FORMAT_LONG,			// jobs -l: con el PID de cada proceso
			JOB_FORMAT_PID				// jobs -p: el PID del primer proceso
		} t_job_format;

	#pragma endregion

	#pragma region "Structures"

		// Un proceso de un trabajo, con su estado de waitpid
		typedef struct s_process {
			pid_t				pid;
			int					status;
			t_process_state		state;
			char				*text;			// la orden de este proceso
			struct s_process	*next;
		} t_process;

		// Un pipeline, un comando externo o un subshell, en primer o segundo plano. Todos los
		// hijos que se esperan forman parte de un trabajo, así Ctrl+Z detiene también los de
		// primer plano. Con control de trabajos, el trabajo es un grupo de procesos
		typedef struct s_job {
			int					number;			// [1], [2]...
			pid_t				pgid;			// 0 sin control de trabajos
			t_process			*processes;
			int					foreground;
			int					notified;		// su último cambio de estado ya se ha avisado
			int					kept;			// en un script, se queda en la tabla sin avisar hasta su próximo cambio
			int					launching;		// en segundo plano y aún sin todos sus procesos: nadie más lo ve
			int					no_hangup;		// disown -h
			int					collected;		// recogido por el wait en curso: queda avisado al acabar
			int					waited;			// recogido por wait sin argumentos: no guarda su estado
			int					pending;		// en marcha al empezar un wait -n
			int					inherited;		// de la tabla del padre, en un hijo: no es suyo
			int					internal;		// de una sustitución: sin número ni grupo propio, no se lista ni se avisa
			int					has_tmodes;
			struct termios		tmodes;			// los del terminal cuando se detuvo, para fg
			char				*wd;			// directorio en el que se lanzó
			struct s_job		*next;
		} t_job;

	#pragma endregion

#pragma endregion

#pragma region "Match"

	// Cómo nombra una palabra a un trabajo detenido con auto_resume
	enum e_job_match { JOB_MATCH_PREFIX, JOB_MATCH_EXACT, JOB_MATCH_SUBSTRING };

#pragma endregion

#pragma region "Methods"

	// Tabla
	t_job	*job_start(int foreground);
	t_job	*job_start_internal(int foreground);
	pid_t	job_spawn(t_job *job);
	void	job_add_process(t_job *job, pid_t pid, char *text);
	void	job_abandon(t_job *job);
	int		job_wait(t_job *job, int *codes);
	void	job_background(t_job *job);
	t_job	*job_by_number(int number);
	t_job	*jobs_list(void);
	int		job_is_running(const t_job *job);
	int		job_is_stopped(const t_job *job);
	int		job_is_done(const t_job *job);
	int		job_exit_code(const t_job *job);
	pid_t	job_last_pid(const t_job *job);
	void	job_delete(t_job *job);
	void	jobs_clear(void);
	void	jobs_inherit(void);
	int		jobs_have_stopped(void);
	int		jobs_have_running(void);
	int		jobs_block_exit(void);

	// Estado
	void	jobs_reap(void);
	int		jobs_wait_change(void);
	void	jobs_notify(void);
	void	jobs_notify_status(void);
	void	jobs_cleanup(void);
	void	jobs_notify_point(void);
	void	job_collected(t_job *job);
	void	jobs_collected_apply(int cleanup);
	int		jobs_need_notify(void);
	void	job_print(t_job *job, t_job_format format, int fd);
	char	job_marker(const t_job *job);
	void	jobs_set_current(t_job *job);
	t_job	*job_current(void);
	t_job	*job_previous(void);

	// Referencias %n, %+, %-, %texto y %?texto
	t_job	*job_find(const char *spec, const char *builtin, int *ambiguous);
	t_job	*job_find_stopped(const char *name, int match);
	t_job	*job_of_pid(pid_t pid);
	int		job_spec_error(const char *builtin, const char *spec, int ambiguous);
	int		job_kill(const t_job *job, int sig);

	// fg y bg
	int		job_continue(t_job *job, int foreground);

	// Estados guardados de los procesos en segundo plano que ya se han recogido, para wait
	void	saved_status_add(pid_t pid, int status);
	int		saved_status_find(pid_t pid, int *status);
	void	saved_status_delete(pid_t pid);
	void	saved_status_clear(void);

	// Control de trabajos: grupos de procesos y terminal
	void	job_control_initialize(void);
	int		job_control_active(void);
	int		job_control_terminal(void);
	void	job_control_child(t_job *job);
	void	job_control_give_terminal(pid_t pgid, const struct termios *modes);
	void	job_control_take_terminal(int restore_modes);
	void	job_control_end(void);
	void	jobs_hangup(int all);
	void	jobs_terminate_stopped(void);

#pragma endregion
