#pragma once

// Entorno acotado para el fuzzing del ejecutor (tests/fuzz/run.sh exec), solo con
// -DSH42_SANDBOX: sin execve, con un tope de procesos por entrada y con kill y ulimit
// limitados a lo que no puede salirse de la entrada ni parecer un fallo del shell. En el
// shell normal las funciones no hacen nada

#pragma region "Includes"

	#include <sys/types.h>
	#include <sys/resource.h>

#pragma endregion

#pragma region "Methods"

	#ifdef SH42_SANDBOX
		void	sandbox_initialize(void);
		int		sandbox_fork_allowed(void);
		void	sandbox_child(void);
		int		sandbox_kill_allowed(pid_t pid, int sig);
		void	sandbox_child_status(pid_t pid, int status);
		int		sandbox_rlimit_allowed(int resource);
		void	sandbox_rlimit(int resource, struct rlimit *rlim);
	#else
		static inline void	sandbox_initialize(void) {}
		static inline int	sandbox_fork_allowed(void) { return (1); }
		static inline void	sandbox_child(void) {}
		static inline int	sandbox_kill_allowed(pid_t pid, int sig) { (void)pid; (void)sig; return (1); }
		static inline void	sandbox_child_status(pid_t pid, int status) { (void)pid; (void)status; }
		static inline int	sandbox_rlimit_allowed(int resource) { (void)resource; return (1); }
		static inline void	sandbox_rlimit(int resource, struct rlimit *rlim) { (void)resource; (void)rlim; }
	#endif

#pragma endregion
