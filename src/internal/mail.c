#pragma region "Includes"

	#include "internal/mail.h"
	#include "internal/cleanup.h"
	#include "internal/dirs.h"
	#include "internal/shell.h"
	#include "expansion/expansion.h"
	#include "utils/utils.h"

	#include <dirent.h>
	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>
	#include <sys/stat.h>
	#include <time.h>
	#include <unistd.h>

#pragma endregion

// El aviso de correo, como mailcheck.c de bash. Los buzones son los de MAILPATH (fichero?mensaje
// o fichero%mensaje, separados por :) o, sin ella, el de MAIL. De cada uno se guarda la fecha de
// modificación, la de acceso y el tamaño; antes de cada PS1, si han pasado MAILCHECK segundos,
// un buzón que ha cambiado se avisa con su mensaje, expandido como entre comillas dobles con $_
// valiendo el nombre del buzón. Con mailwarn, también un buzón que se ha leído

#pragma region "Variables"

	typedef struct s_mailbox {
		char		*name;			// ruta absoluta
		char		*message;		// el de MAILPATH, o NULL
		time_t		access_time;
		time_t		mod_time;
		off_t		size;
	} t_mailbox;

	static t_mailbox	*g_boxes;
	static size_t		g_count;
	static time_t		g_last_check;		// 0 hasta la primera vez que se pone el reloj

#pragma endregion

#pragma region "Stat"

	// Un directorio con cur, tmp y new es un buzón Maildir: su tamaño es la suma de los mensajes
	// de new y cur, la fecha de modificación la del más reciente y la de acceso la del último
	// leído, como mailstat de bash. Un directorio sin ellos se mira como un fichero
	static int mail_stat(const char *path, struct stat *info) {
		int status = stat(path, info);
		if (status || !S_ISDIR(info->st_mode)) return (status);

		struct stat	result = *info;
		struct stat	sub;
		const char	*parts[] = { "cur", "tmp", "new" };
		result.st_size = 0;
		for (int i = 0; i < 3; ++i) {
			char *dir = ft_strjoin_sep(path, "/", parts[i], J_FREE_NONE);
			int found = (dir && !stat(dir, &sub) && S_ISDIR(sub.st_mode));
			free(dir);
			if (!found) return (0);
			if (i == 0)	result.st_atime = sub.st_atime;
			else		result.st_mtime = sub.st_mtime;
		}

		time_t atime = 0, mtime = 0;
		for (int i = 0; i < 2; ++i) {
			char	*dir = ft_strjoin_sep(path, "/", (i) ? "cur" : "new", J_FREE_NONE);
			DIR		*stream = (dir) ? opendir(dir) : NULL;
			if (!stream) {
				free(dir);
				return (0);
			}
			struct dirent *entry;
			while ((entry = readdir(stream))) {
				if (entry->d_name[0] == '.') continue;
				char *file = ft_strjoin_sep(dir, "/", entry->d_name, J_FREE_NONE);
				if (file && !stat(file, &sub)) {
					result.st_size += sub.st_size;
					if (sub.st_atime != sub.st_mtime && sub.st_atime > atime) atime = sub.st_atime;
					if (sub.st_mtime > mtime) mtime = sub.st_mtime;
				}
				free(file);
			}
			closedir(stream);
			free(dir);
		}
		result.st_atime = atime;
		if (mtime) result.st_mtime = mtime;
		*info = result;
		return (0);
	}

	static void mailbox_update(t_mailbox *box) {
		struct stat info;

		if (mail_stat(box->name, &info)) return;
		box->mod_time = info.st_mtime;
		box->access_time = info.st_atime;
		box->size = info.st_size;
	}

#pragma endregion

#pragma region "List"

	void mail_clear(void) {
		for (size_t i = 0; i < g_count; ++i) {
			free(g_boxes[i].name);
			free(g_boxes[i].message);
		}
		free(g_boxes);
		g_boxes = NULL;
		g_count = 0;
	}

	// Un buzón nuevo empieza con las fechas de la última comprobación (o del arranque) y tamaño
	// 0. Si ya está en la lista, se le ponen sus datos de ahora, como add_mail_file
	static void mailbox_add(const char *file, const char *message) {
		char *name = (file[0] == '/') ? ft_strdup(file) : ft_strjoin_sep(shell.dirs.cwd ? shell.dirs.cwd : "", "/", file, J_FREE_NONE);
		if (!name) return;

		for (size_t i = 0; i < g_count; ++i) {
			if (strcmp(g_boxes[i].name, name)) continue;
			mailbox_update(&g_boxes[i]);
			free(name);
			return;
		}

		t_mailbox *grown = realloc(g_boxes, (g_count + 1) * sizeof(t_mailbox));
		g_boxes = grown;
		time_t base = (g_last_check) ? g_last_check : (time_t)shell.started;
		g_boxes[g_count++] = (t_mailbox){ name, (message) ? ft_strdup(message) : NULL, base, base, 0 };
	}

	// El mensaje de un elemento de MAILPATH empieza detrás del primer ? o % sin \ delante
	static char *message_start(char *spec) {
		for (char *s = spec; *s; ++s) {
			if (*s == '\\' && s[1]) {
				s++;
				continue;
			}
			if (*s == '?' || *s == '%') return (s);
		}
		return (NULL);
	}

	// La lista sale otra vez de MAILPATH o de MAIL, como remember_mail_dates
	static void mail_remember(void) {
		const char *paths = variable_scalar_get(shell.env, "MAILPATH");
		shell.error = 0;
		if (!paths) {
			const char *mail = variable_scalar_get(shell.env, "MAIL");
			shell.error = 0;
			if (mail) mailbox_add(mail, NULL);
			return;
		}

		char *copy = ft_strdup(paths);
		char *save = copy;
		while (save) {
			char *spec = save;
			save = strchr(save, ':');
			if (save) *save++ = '\0';
			if (!*spec) continue;

			char *message = message_start(spec);
			if (message && message[1])	*message++ = '\0';
			else						message = NULL;
			mailbox_add(spec, message);
		}
		free(copy);
	}

#pragma endregion

#pragma region "Variables"

	// MAIL o MAILPATH han cambiado: la lista se rehace. MAILCHECK pone el reloj en marcha
	void mail_variable_changed(const char *name) {
		if (!strcmp(name, "MAILCHECK")) {
			g_last_check = time(NULL);
			return;
		}
		mail_clear();
		mail_remember();
	}

	// Al empezar el modo interactivo, tras el fichero de arranque, como init_mail_dates
	void mail_initialize(void) {
		g_last_check = time(NULL);
		if (!g_count) mail_remember();
	}

#pragma endregion

#pragma region "Check"

	// MAILCHECK con un número no negativo, y han pasado esos segundos (0: siempre)
	static int time_to_check(void) {
		const char	*value = variable_scalar_get(shell.env, "MAILCHECK");
		long		seconds = 0;
		shell.error = 0;

		if (!value || !dirs_legal_number(value, &seconds) || seconds < 0) return (0);
		return (!seconds || time(NULL) - g_last_check >= seconds);
	}

	// El mensaje, expandido como entre comillas dobles. Si falla, una línea vacía
	static void mail_notify(const char *message) {
		int		exit_code = shell.exit_code;
		char	*text = expand_text(message, strlen(message), SEGMENT_DOUBLE, 0);

		shell.exit_code = exit_code;
		shell.discard = DISCARD_NONE;
		printf("%s\n", (text) ? text : "");
		fflush(stdout);
		free(text);
	}

	static void mailbox_check(t_mailbox *box) {
		struct stat	info;
		int			exists = !mail_stat(box->name, &info);

		// Ha cambiado la fecha de modificación de un buzón con algo. Si se ha vaciado, se
		// apunta y no se avisa
		if (exists && info.st_size > 0 && box->mod_time < info.st_mtime) {
			int			bigger = (info.st_size > box->size);
			const char	*message = (box->message) ? box->message : "You have mail in $_";

			mailbox_update(box);
			variable_scalar_set(shell.env, "_", box->name, 0, VAR_NONE, 0);
			if (box->access_time < box->mod_time || bigger) {
				if (!box->message && box->access_time < box->mod_time && bigger) message = "You have new mail in $_";
				mail_notify(message);
			}
			else return;
		}
		else if (exists && !info.st_size && box->size > 0) mailbox_update(box);

		if (!shell.options.mailwarn || mail_stat(box->name, &info) || !info.st_size || box->access_time >= info.st_atime) return;
		mailbox_update(box);
		printf("The mail in %s has been read\n", box->name);
		fflush(stdout);
	}

	// Antes de cada PS1, si toca. $_ se deja como estaba
	void mail_check(void) {
		if (!time_to_check()) return;

		const char	*value = variable_scalar_get(shell.env, "_");
		char		*last = (value) ? ft_strdup(value) : NULL;
		shell.error = 0;

		t_cleanup cleanup;
		cleanup_push(&cleanup, free, last);
		for (size_t i = 0; i < g_count; ++i) {
			if (!*g_boxes[i].name) continue;
			mailbox_check(&g_boxes[i]);
		}
		cleanup_pop(&cleanup);

		if (last)	variable_scalar_set(shell.env, "_", last, 0, VAR_NONE, 0);
		else		variable_unset(shell.env, "_", 0);
		shell.error = 0;
		free(last);
		g_last_check = time(NULL);
	}

#pragma endregion
