#pragma region "Includes"

	#include "executor/executor.h"
	#include "internal/shell.h"
	#include "utils/utils.h"

	#include <stdio.h>
	#include <string.h>
	#include <unistd.h>

	// Formatos de bash sin TIMEFORMAT y con time -p
	#define TIME_FORMAT_DEFAULT		"\nreal\t%3lR\nuser\t%3lU\nsys\t%3lS"
	#define TIME_FORMAT_POSIX		"real %2R\nuser %2U\nsys %2S"
	// Más de tres decimales no tienen sentido: la medida va en milésimas
	#define TIME_PRECISION_MAX		3

#pragma endregion

#pragma region "Measure"

	// Una duración en milésimas, como la redondea bash
	typedef struct s_duration {
		long	seconds;
		long	millis;
	} t_duration;

	void time_start(struct timespec *start, struct rusage *self, struct rusage *children) {
		clock_gettime(CLOCK_MONOTONIC, start);
		getrusage(RUSAGE_SELF, self);
		getrusage(RUSAGE_CHILDREN, children);
	}

	static long timeval_micros(const struct timeval *value) {
		return (value->tv_sec * 1000000L + value->tv_usec);
	}

	static t_duration duration_from_micros(long micros) {
		t_duration duration;

		if (micros < 0) micros = 0;
		duration.seconds = micros / 1000000L;
		duration.millis = (micros % 1000000L) / 1000L;
		return (duration);
	}

#pragma endregion

#pragma region "Format"

	#pragma region "Value"

		// Segundos con p decimales (truncados, como bash), o XmY.YYYs con l
		static void format_duration(t_text *out, t_duration value, int precision, int long_format) {
			char buffer[64];
			long seconds = value.seconds;

			if (long_format) {
				snprintf(buffer, sizeof(buffer), "%ldm", seconds / 60);
				text_append(out, buffer, strlen(buffer));
				seconds %= 60;
			}

			snprintf(buffer, sizeof(buffer), "%ld", seconds);
			text_append(out, buffer, strlen(buffer));
			if (precision > 0) {
				long fraction = value.millis;
				for (int i = precision; i < TIME_PRECISION_MAX; ++i) fraction /= 10;
				snprintf(buffer, sizeof(buffer), ".%0*ld", precision, fraction);
				text_append(out, buffer, strlen(buffer));
			}
			if (long_format) text_append_char(out, 's');
		}

		// %P: el porcentaje de CPU, (user + sys) / real, con dos decimales truncados y la
		// medida en microsegundos, como timeval_to_cpu de bash
		static void format_percent(t_text *out, long real, long user, long sys) {
			char		buffer[64];
			long long	percent = 0;

			if (real > 0) percent = ((long long)(user + sys) * 10000LL) / real;
			snprintf(buffer, sizeof(buffer), "%lld.%02lld", percent / 100, percent % 100);
			text_append(out, buffer, strlen(buffer));
		}

	#pragma endregion

	#pragma region "Invalid"

		// El carácter va tal cual, aunque sea el NUL del final de un %l
		static void invalid_character(char character) {
			t_text message = {0};

			const char *prefix = error_prefix();
			text_append(&message, prefix, strlen(prefix));
			text_append(&message, ": TIMEFORMAT: `", 15);
			text_append_char(&message, character);
			text_append(&message, "': invalid format character\n", 28);

			size_t	len = message.len;
			char	*line = text_take(&message);
			if (line) write(STDERR_FILENO, line, len);
			free(line);
		}

	#pragma endregion

	// Como print_formatted_time de bash. Un carácter no válido avisa y no escribe nada más
	static int format_time(t_text *out, const char *format, long real, long user, long sys) {
		for (const char *c = format; *c; ++c) {
			if (*c != '%' || !c[1]) {
				text_append_char(out, *c);
				continue;
			}

			c++;
			if (*c == '%') {
				text_append_char(out, '%');
				continue;
			}
			if (*c == 'P') {
				format_percent(out, real, user, sys);
				continue;
			}

			int precision = TIME_PRECISION_MAX;
			if (*c >= '0' && *c <= '9') {
				precision = *c - '0';
				if (precision > TIME_PRECISION_MAX) precision = TIME_PRECISION_MAX;
				c++;
			}
			int long_format = (*c == 'l');
			if (long_format) c++;

			long micros = 0;
			if (*c == 'R')			micros = real;
			else if (*c == 'U')		micros = user;
			else if (*c == 'S')		micros = sys;
			else {
				invalid_character(*c);
				return (1);
			}
			format_duration(out, duration_from_micros(micros), precision, long_format);
		}

		return (0);
	}

#pragma endregion

#pragma region "Report"

	// Escribe en el stderr del shell lo que ha durado el pipeline, con TIMEFORMAT. Si existe y
	// está vacía no escribe nada
	void time_report(const struct timespec *start, const struct rusage *self, const struct rusage *children, int posix) {
		struct timespec	end;
		struct rusage	self_end, children_end;

		clock_gettime(CLOCK_MONOTONIC, &end);
		getrusage(RUSAGE_SELF, &self_end);
		getrusage(RUSAGE_CHILDREN, &children_end);

		long real = (end.tv_sec - start->tv_sec) * 1000000L + (end.tv_nsec - start->tv_nsec) / 1000L;
		long user = timeval_micros(&self_end.ru_utime) - timeval_micros(&self->ru_utime)
				  + timeval_micros(&children_end.ru_utime) - timeval_micros(&children->ru_utime);
		long sys = timeval_micros(&self_end.ru_stime) - timeval_micros(&self->ru_stime)
				 + timeval_micros(&children_end.ru_stime) - timeval_micros(&children->ru_stime);

		const char *format = TIME_FORMAT_POSIX;
		if (!posix) {
			format = variable_scalar_get(shell.env, "TIMEFORMAT");
			if (!variable_get(shell.env, "TIMEFORMAT", 1)) format = TIME_FORMAT_DEFAULT;
		}
		if (!format || !*format) return;

		t_text out = {0};
		if (format_time(&out, format, real, user, sys)) {
			free(text_take(&out));
			return;
		}
		text_append_char(&out, '\n');

		size_t	len = out.len;
		char	*report = text_take(&out);
		if (report) write(STDERR_FILENO, report, len);
		free(report);
	}

#pragma endregion
