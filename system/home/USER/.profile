# ~/.profile: executed by the command interpreter for login shells.
# This file is not read by bash(1), if ~/.bash_profile or ~/.bash_login
# exists.
# see /usr/share/doc/bash/examples/startup-files for examples.
# the files are located in the bash-doc package.

# the default umask is set in /etc/profile; for setting the umask
# for ssh logins, install and configure the libpam-umask package.
#umask 022

# if running bash
if [ -n "$BASH_VERSION" ]; then
    # include .bashrc if it exists
    if [ -f "$HOME/.bashrc" ]; then
	. "$HOME/.bashrc"
    fi
fi

# set PATH so it includes user's private bin if it exists
if [ -d "$HOME/bin" ] ; then
    PATH="$HOME/bin:$PATH"
fi

# set PATH so it includes user's private bin if it exists
if [ -d "$HOME/.local/bin" ] ; then
    PATH="$HOME/.local/bin:$PATH"
fi

# The permission helper must belong to the screen login, so it starts here instead of as a user service (that one is masked)
if [ "$(tty)" = /dev/tty1 ] && [ ! -e "$HOME/no-denial" ]; then (while sleep 5; do denial-polkit-agent; done >/dev/null 2>&1 &); fi


# GTK 4 apps crash with this Denial version without the fix, and must draw with OpenGL: Vulkan would use the processor here
export LD_PRELOAD=/usr/local/lib/a9/gtk-dmabuf-fix.so GTK_A11Y=none GSK_RENDERER=ngl

# Denial on the phone screen; a file named no-denial in the home folder keeps the text login
if [ "$(tty)" = /dev/tty1 ] && [ ! -e "$HOME/no-denial" ]; then exec denial-session >"$HOME/denial.log" 2>&1; fi
