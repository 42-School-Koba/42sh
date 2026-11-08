// tilde expansion

// ~			→ $HOME (o home del usuario actual)
// ~user		→ home del usuario "user" (getpwnam)
// ~/path		→ $HOME/path
// ~user/path	→ /home/user/path

// ~+			→ $PWD (tu cwd interno)
// ~-			→ $OLDPWD (getenv("OLDPWD"))

// ~N			→ DIRSTACK[N] (tu stack[N])
// ~+N			→ DIRSTACK[N] (igual que ~N)
// ~-N			→ DIRSTACK[longitud - N] (desde el final)
