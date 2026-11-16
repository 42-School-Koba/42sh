#pragma once

#pragma region "Includes"

	#include <limits.h>
	#include <sys/types.h>
	#include <time.h>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		enum e_hist_type {
			HIST_MEM,
			HIST_FILE
		};

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_HIST_ENTRY {
			char	*line;
			time_t	timestamp;
			size_t	length;
			int		saved;			// ya está en el fichero: al salir o con history -a no se escribe otra vez
		} HIST_ENTRY;

		// Entradas leídas de un fichero
		typedef struct s_hist_list {
			HIST_ENTRY	*entries;
			size_t		count;
			size_t		capacity;
		}	t_hist_list;

		// El fichero bloqueado mientras se mezcla y se escribe
		typedef struct s_hist_lock {
			int		fd;
			int		regular;		// fichero normal: se bloquea, se lee y se reemplaza con rename
			mode_t	mode;			// permisos que conserva el reemplazo
			char	path[PATH_MAX];
		}	t_hist_lock;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	//	-------- EXPANSION ---------
	int			history_expand_line(const char *line, int quote, char **output);
	void		history_histchars_set(const char *value);
	void		history_histchars_init(void);
	void		history_expansion_free(void);
	//	---------- SEARCH ----------
	int			history_search();
	void		history_search_redisplay();
	//	----------- SIZE -----------
	size_t		history_size_get(int type);
	void		history_size_set(size_t value, int type);
	void		history_size_unset(int type);
	//	----------- FILE -----------
	int			hist_list_push(t_hist_list *list, char *line, time_t timestamp);
	void		hist_list_free(t_hist_list *list);
	int			hist_file_load(const char *path, t_hist_list *list);
	int			hist_file_lock(const char *path, t_hist_lock *lock, t_hist_list *list);
	void		hist_file_unlock(t_hist_lock *lock);
	int			hist_file_store(t_hist_lock *lock, HIST_ENTRY *const *entries, size_t count);
	//	---------- LOCAL -----------
	void		history_file_set(const char *filename);
	int			history_read_append(const char *filename);
	int			history_read(const char *filename);
	int			history_write(const char *filename, int append);
	void		history_file_clear();
	//	----------- ADD ------------
	void		history_hist_control_set(const char *value);
	void		history_hist_ignore_set(const char *value);
	int			history_add(char *line, int force);
	//	---------- REMOVE ----------
	void		history_remove_position(size_t pos);
	void		history_remove_offset_range(size_t start, size_t end);
	int			history_remove_offset(int offset);
	void		history_remove_current(int remove_event);
	void		history_remove_last_if_added(int remove_event);
	void		history_keep_last();
	int			history_last_pushed();
	//	---------- CLEAR -----------
	void		history_clear();
	void		history_forget();
		//	---------- GET -------------
	HIST_ENTRY	*history_entry_position(size_t pos);
	HIST_ENTRY	*history_entry_offset(int offset);
	HIST_ENTRY	*history_entry_current();
	HIST_ENTRY	*history_entry_last_if_added();
	size_t		history_position();
	size_t		history_position_offset(int offset, size_t *out);
	size_t		history_position_query(int offset, const char *query, size_t *out);
	size_t		history_length();
	size_t		history_event();
	size_t		history_histcmd();
	//	--------- NAVIGATE ---------
	char		*history_prev();
	char		*history_next();
	void		history_set_pos(size_t pos);
	void		history_set_pos_last();
	//	----------P_PRINT -----------
	void		history_hist_timeformat_set(const char *format);
	int			history_print_range(size_t start, size_t end, int reverse, int hide_pos);
	int			history_print(size_t offset, int hide_pos);
	//	-------- INITIALIZE --------
	int			history_initialize();

#pragma endregion
