#pragma once

#pragma region "Methods"

	// El aviso de correo: MAIL, MAILPATH, MAILCHECK y mailwarn (mail.c)
	void	mail_initialize(void);
	void	mail_variable_changed(const char *name);
	void	mail_check(void);
	void	mail_clear(void);

#pragma endregion
