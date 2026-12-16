set -l cmds studio gui install update revert uninstall status targets ping reload explain profile doctor probe list-devices validate start stop version help
complete -c precislide -f
complete -c precislide -n "not __fish_seen_subcommand_from $cmds" -a "$cmds"
complete -c precislide -s s -l socket -d "Daemon UNIX socket path" -r
complete -c precislide -s c -l config -d "Alternate config.toml path" -r
complete -c precislide -s d -l device -d "Touchpad event device path" -r
complete -c precislide -n "__fish_seen_subcommand_from update" -l check -d "Only check whether an update exists"
complete -c precislide -n "__fish_seen_subcommand_from uninstall" -l purge -d "Also remove user configuration and state"
complete -c precislide -s h -l help -d "Show help"
complete -c precislide -s v -l version -d "Show version"
