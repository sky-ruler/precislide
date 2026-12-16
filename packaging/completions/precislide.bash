_precislide_completions() {
    local cur prev cmds
    cur="${COMP_WORDS[COMP_CWORD]}"
    prev="${COMP_WORDS[COMP_CWORD-1]}"
    cmds="studio gui install update revert uninstall status targets ping reload explain profile doctor probe list-devices validate start stop version help"

    case "${prev}" in
        -c|--config|-s|--socket|-d|--device)
            COMPREPLY=( $(compgen -f -- "${cur}") )
            return 0
            ;;
        update)
            COMPREPLY=( $(compgen -W "--check --version" -- "${cur}") )
            return 0
            ;;
        uninstall)
            COMPREPLY=( $(compgen -W "--purge --yes" -- "${cur}") )
            return 0
            ;;
        install)
            COMPREPLY=( $(compgen -W "--prefix" -- "${cur}") )
            return 0
            ;;
    esac

    if [[ "${cur}" == -* ]]; then
        COMPREPLY=( $(compgen -W "-c --config -s --socket -d --device -h --help -v --version" -- "${cur}") )
        return 0
    fi
    COMPREPLY=( $(compgen -W "${cmds}" -- "${cur}") )
}
complete -F _precislide_completions precislide
