#pragma region "Includes"

	#include "parser/lexer.h"

	#include <stdio.h>
	#include <stdlib.h>
	#include <string.h>

#pragma endregion

#pragma region "Enter"

	// Prepara el lexer para leer el contenido de $(...) como un comando nuevo. El estado de la
	// palabra en curso se guarda, y lo que se lea de la entrada se apunta en capture
	void lex_enter_substitution(t_lexer *lexer, t_lexer_context *saved, t_text *capture) {
		saved->last_type = lexer->last_type;
		saved->before_last_type = lexer->before_last_type;
		saved->third_last_type = lexer->third_last_type;
		saved->command_position = lexer->command_position;
		saved->prefix_seen = lexer->prefix_seen;
		saved->redirect_target = lexer->redirect_target;
		saved->alias_next = lexer->alias_next;
		saved->case_pattern = lexer->case_pattern;
		saved->after_pipe = lexer->after_pipe;
		saved->recording = lexer->recording;
		saved->record = lexer->record;
		saved->capture = lexer->capture;
		saved->heredocs = lexer->heredocs;

		lexer->last_type = TOKEN_NEWLINE;
		lexer->before_last_type = TOKEN_NEWLINE;
		lexer->third_last_type = TOKEN_NEWLINE;
		lexer->command_position = 1;
		lexer->prefix_seen = 0;
		lexer->redirect_target = 0;
		lexer->alias_next = 0;
		lexer->case_pattern = 0;
		lexer->after_pipe = 0;
		lexer->recording = 0;
		memset(&lexer->record, 0, sizeof(t_text));
		lexer->capture = capture;
		lexer->heredocs = NULL;
	}

#pragma endregion

#pragma region "Unterminated"

	// En el hijo de una sustitución, los heredocs sin cerrar de las de dentro ya se avisaron al
	// analizar la orden de fuera, y su cuerpo ya va en el texto
	static int g_quiet_unterminated;

	void lex_quiet_unterminated(void) {
		g_quiet_unterminated = 1;
	}

	// Un heredoc de $(cat <<EOF) no tiene salto de línea dentro. Como bash, se avisa y su cuerpo
	// se lee al llegar al siguiente salto de línea de fuera, antes que los que ya esperaban allí:
	// en cat <<A $(cat <<B), el primer cuerpo es el de B.
	// Se descarta, porque el nodo que lo esperaba se libera al cerrar la sustitución. Los que
	// vienen de una sustitución más interna ya tienen su aviso
	static void keep_unterminated(t_lexer *lexer, t_lexer_context *saved) {
		int count = 0;

		if (!lexer->heredocs) return;
		for (t_pending_heredoc *pending = lexer->heredocs; pending; pending = pending->next) {
			if (pending->heredoc) count++;
		}
		if (count && !g_quiet_unterminated) {
			char		message[128];
			const char	*plural = "s";

			if (count == 1) plural = "";
			snprintf(message, sizeof(message), "command substitution: %d unterminated here-document%s", count, plural);
			parser_warning(lexer, message, lexer->line);
		}

		// Todos, los de esta y los de las de dentro, se añadirán también al texto de esta
		t_heredoc_tail *bodies = lex_alloc(sizeof(t_heredoc_tail));
		memset(bodies, 0, sizeof(t_heredoc_tail));
		bodies->refs = 1;
		for (t_pending_heredoc *pending = lexer->heredocs; pending; pending = pending->next) {
			t_heredoc_tail *chain = pending->bodies;
			while (chain && chain != bodies && chain->outer) chain = chain->outer;
			if (chain == bodies) continue;
			if (chain)	chain->outer = bodies;
			else		pending->bodies = bodies;
			bodies->refs++;
		}
		heredoc_tail_release(lexer->closed_bodies);
		lexer->closed_bodies = bodies;

		// Detrás de los de otras sustituciones, que son los primeros sin nodo, y delante del resto
		t_pending_heredoc **position = &saved->heredocs;
		while (*position && !(*position)->heredoc) position = &(*position)->next;

		lex_detach_heredocs(lexer->heredocs);
		t_pending_heredoc *last = lexer->heredocs;
		while (last->next) last = last->next;
		last->next = *position;
		*position = lexer->heredocs;
		lexer->heredocs = NULL;
	}

#pragma endregion

#pragma region "Leave"

	// Recupera el estado de la palabra que contiene la sustitución. Lo leído pasa a su texto
	// original y, si esta sustitución está dentro de otra, también a la captura de la de fuera
	void lex_leave_substitution(t_lexer *lexer, t_lexer_context *saved) {
		t_text *capture = lexer->capture;

		keep_unterminated(lexer, saved);
		lex_drop_heredocs(&lexer->heredocs);
		text_free(&lexer->record);

		lexer->last_type = saved->last_type;
		lexer->before_last_type = saved->before_last_type;
		lexer->third_last_type = saved->third_last_type;
		lexer->command_position = saved->command_position;
		lexer->prefix_seen = saved->prefix_seen;
		lexer->redirect_target = saved->redirect_target;
		lexer->alias_next = saved->alias_next;
		lexer->case_pattern = saved->case_pattern;
		lexer->after_pipe = saved->after_pipe;
		lexer->recording = saved->recording;
		lexer->record = saved->record;
		lexer->capture = saved->capture;
		lexer->heredocs = saved->heredocs;

		if (lexer->recording)	text_append(&lexer->record, capture->value, capture->len);
		if (lexer->capture)		text_append(lexer->capture, capture->value, capture->len);
	}

#pragma endregion
