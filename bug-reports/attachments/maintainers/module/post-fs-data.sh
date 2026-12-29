#!/system/bin/sh
# Two maintainers, one per line (build.prop values can't contain a newline, so set it here)
resetprop ro.neva.maintainer "$(printf 'Anh Vinh (@ping2109official)\nJames Guthrie (@jamesjguthrie)')"
