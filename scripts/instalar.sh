#!/usr/bin/env bash
# instalar.sh — instala o MentorIA no Linux a partir desta pasta (o pacote baixado do GitHub, ou
# out/dist/linux-x86_64 do build), com tudo o que o app precisa do sistema. Vai na raiz do pacote
# (dist_linux, no build.sh); o ./build.sh install também passa por ele.
#
# Uso: ./instalar.sh [--prefixo PASTA] [--sem-pacotes] [--desinstalar]
#
#   (nada)           confere o que o app precisa do sistema, instala o que falta pelo gerenciador de
#                    pacotes (pacman, apt, dnf ou zypper; a senha é pedida pelo sudo) e instala o
#                    MentorIA em ~/.local (como root, em /usr/local)
#   --prefixo PASTA  instala em PASTA (um caminho absoluto) em vez do padrão
#   --sem-pacotes    não instala pacotes do sistema: o que faltar para a instalação, com o comando
#                    que resolve
#   --desinstalar    tira do prefixo o que a instalação pôs (pela lista dela); a pasta de dados, com
#                    o banco, fica
#
# O que o app precisa do sistema: a glibc 2.34 ou mais nova; a SDL3 3.2 ou mais nova (a janela); a
# libcurl 8 ou mais nova (os títulos e as miniaturas do YouTube); o xdg-open (abrir links, PDFs e
# vídeos); e um seletor de arquivos, o portal do sistema ou o zenity (o PDF de um edital). Depois
# de copiar, confere que o programa acha todas as bibliotecas e roda.
#
# Os arquivos vão cada um por um temporário ao lado do destino e um mv por cima (o app aberto
# continua com o binário velho até fechar; nunca um arquivo pela metade), e o que a instalação
# anterior pôs e esta não traz sai (a lista fica em lib/mentoria/instalados.txt). Só os caminhos do
# MentorIA entram e saem: um pacote que traga outro é recusado antes de copiar, e uma lista velha
# ou estragada não apaga nada fora deles. A pasta de dados (~/.local/share/concurseiro, com o
# banco) nunca é tocada.
set -euo pipefail

say() { printf '%s\n' "$*"; }
die() {
    printf 'instalar.sh: %s\n' "$*" >&2
    exit 1
}

pacote="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
prefixo=""
pacotes=1
desinstalar=0
while (($# > 0)); do
    case "$1" in
        --prefixo)
            (($# >= 2)) || die "--prefixo pede uma pasta"
            prefixo="$2"
            shift 2
            ;;
        --sem-pacotes) pacotes=0 && shift ;;
        --desinstalar) desinstalar=1 && shift ;;
        -h | --ajuda | --help)
            sed -n '2,/^set -euo/p' "${BASH_SOURCE[0]}" | sed '$d; s/^# \{0,1\}//'
            exit 0
            ;;
        *) die "opção desconhecida: $1 (veja ./instalar.sh --ajuda)" ;;
    esac
done
if [[ -z "$prefixo" ]]; then
    if ((EUID == 0)); then prefixo=/usr/local; else prefixo="$HOME/.local"; fi
fi
[[ "$prefixo" == /* ]] || die "o prefixo precisa ser um caminho absoluto (veio \"$prefixo\")"
prefixo="${prefixo%/}"
lista="$prefixo/lib/mentoria/instalados.txt"

# dono <caminho relativo>: o caminho é do MentorIA no prefixo, um dos únicos que a instalação grava
# ou apaga: os programas, as bibliotecas, o .desktop, os ícones, as licenças e o brain. Nunca a
# pasta de dados (share/concurseiro, com o banco), nem um caminho absoluto ou com "..".
dono() {
    case "$1" in
        /* | *..* | share/concurseiro | share/concurseiro/*) return 1 ;;
        bin/mentoria | bin/mentoria-* | bin/.debug/mentoria.debug | bin/.debug/mentoria-*.debug \
            | lib/mentoria/* | share/applications/mentoria.desktop \
            | share/icons/hicolor/*/apps/mentoria.png | share/licenses/mentoria/* \
            | share/mentoria/brain/*) return 0 ;;
    esac
    return 1
}

if ((desinstalar)); then
    [[ -f "$lista" ]] || die "não há instalação do MentorIA em $prefixo (falta $lista)"
    while IFS= read -r rel; do
        [[ -n "$rel" ]] || continue
        if ! dono "$rel"; then
            say "a lista cita $rel, que não é do MentorIA: fica onde está" >&2
            continue
        fi
        rm -f -- "${prefixo:?}/$rel"
    done <"$lista"
    rm -f -- "$lista"
    for pasta in share/mentoria/brain share/licenses/mentoria lib/mentoria bin/.debug; do
        [[ -d "$prefixo/$pasta" ]] && find "$prefixo/$pasta" -depth -type d -empty -delete
    done
    rmdir -- "$prefixo/share/mentoria" 2>/dev/null || true
    say "MentorIA desinstalado de $prefixo. Os seus dados (o banco e o brain) continuam em"
    say "${XDG_DATA_HOME:-$HOME/.local/share}/concurseiro."
    exit 0
fi

# ---- O pacote ----------------------------------------------------------------------------------
# Antes de tudo, o que ele traria: um caminho que não é do MentorIA recusa a instalação inteira.
# A licença da raiz é a cópia à vista de quem extrai: a instalada é a de share/licenses/mentoria/.
mapfile -t arquivos < <(cd "$pacote" && find . -type f ! -name SHA256SUMS ! -name instalar.sh \
    ! -path ./LICENSE.md -printf '%P\n' | LC_ALL=C sort)
((${#arquivos[@]} > 0)) || die "o pacote em $pacote está vazio"
for rel in "${arquivos[@]}"; do
    dono "$rel" || die "o pacote traz $rel, que não é um caminho do MentorIA no prefixo"
done
arquivos+=(lib/mentoria/instalados.txt)
if [[ -f "$pacote/SHA256SUMS" ]]; then
    (cd "$pacote" && sha256sum --quiet -c SHA256SUMS) >/dev/null 2>&1 \
        || die "o pacote está corrompido (o SHA256SUMS não confere): baixe-o de novo"
fi
[[ "$(uname -m)" == x86_64 ]] || die "este pacote é para x86-64 (este computador é $(uname -m))"

# ---- O que o app precisa do sistema ------------------------------------------------------------
# ver_maior <a> <b>: a versão a é a b ou mais nova.
ver_maior() { [[ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | head -n 1)" == "$2" ]]; }

ldconfig_bin="$(command -v ldconfig || echo /sbin/ldconfig)"
biblioteca() { "$ldconfig_bin" -p 2>/dev/null | awk -v n="$1" '$1 == n && /x86-64/ { print $NF; exit }'; }

versao_glibc() { getconf GNU_LIBC_VERSION 2>/dev/null | awk '{ print $2 }'; }
# A SDL3 diz a versão no nome do arquivo: libSDL3.so.0.<menor>.<revisão>.
versao_sdl3() {
    local f
    f="$(biblioteca libSDL3.so.0)"
    [[ -n "$f" ]] || return 0
    f="$(readlink -f "$f")"
    if [[ "$f" =~ libSDL3\.so\.0\.([0-9]+)\.([0-9]+)$ ]]; then
        echo "3.${BASH_REMATCH[1]}.${BASH_REMATCH[2]}"
    else
        echo 3
    fi
}
# A libcurl pelo curl do sistema, que é a mesma (o pacote curl a traz em toda distribuição).
versao_libcurl() {
    [[ -n "$(biblioteca libcurl.so.4)" ]] && command -v curl >/dev/null 2>&1 || return 0
    curl --version 2>/dev/null | head -n 1 | grep -o 'libcurl/[0-9.]*' | cut -d/ -f2 || true
}
# O seletor de arquivos do SDL: o portal do sistema (o FileChooser no barramento da sessão) ou,
# sem ele, o zenity.
seletor() {
    local portal=org.freedesktop.portal.Desktop caminho=/org/freedesktop/portal/desktop
    if command -v busctl >/dev/null 2>&1 \
        && busctl --user --timeout=3 introspect "$portal" "$caminho" \
            org.freedesktop.portal.FileChooser >/dev/null 2>&1; then
        echo "o portal do sistema"
    elif command -v gdbus >/dev/null 2>&1 \
        && gdbus introspect --session --dest "$portal" --object-path "$caminho" 2>/dev/null \
            | grep -q org.freedesktop.portal.FileChooser; then
        echo "o portal do sistema"
    elif command -v zenity >/dev/null 2>&1; then
        echo "zenity"
    fi
}

gerenciador=""
for g in pacman apt-get dnf zypper; do
    if command -v "$g" >/dev/null 2>&1; then
        gerenciador="$g"
        break
    fi
done
# O pacote de cada coisa em cada gerenciador.
nome_pacote() {
    case "$gerenciador:$1" in
        pacman:sdl3) echo sdl3 ;;
        apt-get:sdl3) echo libsdl3-0 ;;
        dnf:sdl3) echo SDL3 ;;
        zypper:sdl3) echo libSDL3-0 ;;
        *:curl) echo curl ;;
        *:xdg) echo xdg-utils ;;
        *:seletor) echo zenity ;;
    esac
}

faltam=()
conferir() {
    local v
    faltam=()
    v="$(versao_glibc)"
    if [[ -n "$v" ]] && ver_maior "$v" 2.34; then
        say "  ok     glibc $v"
    else
        say "  falta  glibc 2.34 ou mais nova (esta é a ${v:-desconhecida})"
        die "a glibc não se troca por pacote: o MentorIA pede uma distribuição de 2021 para cá"
    fi
    v="$(versao_sdl3)"
    if [[ -n "$v" ]] && ver_maior "$v" 3.2; then
        say "  ok     SDL3 $v (a janela)"
    else
        say "  falta  SDL3 3.2 ou mais nova (a janela)${v:+: esta é a $v}"
        faltam+=(sdl3)
    fi
    v="$(versao_libcurl)"
    if [[ -n "$v" ]] && ver_maior "$v" 8.0; then
        say "  ok     libcurl $v (os títulos e as miniaturas do YouTube)"
    else
        say "  falta  libcurl 8 ou mais nova (os títulos e as miniaturas do YouTube)${v:+: esta é a $v}"
        faltam+=(curl)
    fi
    if command -v xdg-open >/dev/null 2>&1; then
        say "  ok     xdg-open (abrir links, PDFs e vídeos)"
    else
        say "  falta  xdg-open (abrir links, PDFs e vídeos)"
        faltam+=(xdg)
    fi
    v="$(seletor)"
    if [[ -n "$v" ]]; then
        say "  ok     seletor de arquivos: $v"
    else
        say "  falta  seletor de arquivos (o portal do sistema ou o zenity)"
        faltam+=(seletor)
    fi
}

say "MentorIA: o que o app precisa do sistema"
conferir
if ((${#faltam[@]} > 0)); then
    nomes=()
    for f in "${faltam[@]}"; do nomes+=("$(nome_pacote "$f")"); done
    case "$gerenciador" in
        pacman) comando=(pacman -S --needed "${nomes[@]}") ;;
        apt-get) comando=(apt-get install "${nomes[@]}") ;;
        dnf) comando=(dnf install "${nomes[@]}") ;;
        zypper) comando=(zypper install "${nomes[@]}") ;;
        *) die "este sistema não tem pacman, apt, dnf nem zypper: instale pelo gerenciador dele o que falta acima e rode de novo" ;;
    esac
    root=()
    if ((EUID != 0)); then
        if command -v sudo >/dev/null 2>&1; then root=(sudo); else root=(pkexec); fi
    fi
    ((pacotes)) || die "falta o que está acima; instale com: ${root[*]} ${comando[*]}"
    say "Instalando o que falta: ${root[*]} ${comando[*]}"
    if [[ "$gerenciador" == apt-get ]]; then "${root[@]}" apt-get update; fi
    # A SDL3 3.2 é recente: o que fazer quando a distribuição ainda não a tem.
    repos=""
    if [[ " ${faltam[*]} " == *" sdl3 "* ]]; then
        repos=" (a SDL3 3.2 está nos repositórios do Arch, do Fedora 42, do Debian 13, do Ubuntu"
        repos+=" 25.04, do openSUSE Tumbleweed e dos mais novos)"
    fi
    "${root[@]}" "${comando[@]}" || die "o gerenciador de pacotes não instalou o que falta$repos"
    say "Conferindo de novo"
    conferir
    ((${#faltam[@]} == 0)) || die "ainda falta o que está acima$repos"
fi

# ---- Os arquivos -------------------------------------------------------------------------------
say "Instalando o MentorIA em $prefixo"
if [[ -f "$lista" ]]; then
    while IFS= read -r rel; do
        [[ -n "$rel" ]] || continue
        if ! dono "$rel"; then
            say "instalados.txt cita $rel, que não é do MentorIA: fica onde está" >&2
            continue
        fi
        if [[ " ${arquivos[*]} " != *" $rel "* && -f "$prefixo/$rel" ]]; then
            rm -f -- "${prefixo:?}/$rel"
            say "removido: $prefixo/$rel (a versão nova não o traz)"
        fi
    done <"$lista"
    # As pastas dos símbolos, que as instalações antigas traziam, se ficaram vazias.
    rmdir -- "$prefixo/bin/.debug" "$prefixo/lib/mentoria/.debug" 2>/dev/null || true
fi
# Parar daqui até a lista deixa programas e bibliotecas de versões diferentes (o programa recusa
# abrir e pede a instalação inteira): quem parou fica sabendo na hora.
trap 'say "a instalação parou no meio: rode-a de novo (os programas e as bibliotecas vão juntos)" >&2' EXIT
for rel in "${arquivos[@]}"; do
    # Os temporários de uma instalação interrompida (só os nomes que esta mesma faria).
    rm -f -- "$prefixo/$rel".instalando.*
    [[ "$rel" == lib/mentoria/instalados.txt ]] && continue
    mkdir -p "$prefixo/$(dirname "$rel")"
    cp -p "$pacote/$rel" "$prefixo/$rel.instalando.$$"
    mv -f "$prefixo/$rel.instalando.$$" "$prefixo/$rel"
done
# O menu do sistema não procura no PATH da sessão: o .desktop instalado leva o caminho inteiro. No
# Exec, entre aspas, \ " ` e $ levam uma barra (o escape do argumento) e cada barra vira duas (o
# escape do valor), e % vira %% (Desktop Entry Specification, "The Exec key"); no TryExec, que é
# um valor simples, só a barra dobra.
exe="$prefixo/bin/mentoria"
q="${exe//\\/\\\\\\\\}"
q="${q//\"/\\\\\"}"
q="${q//\`/\\\\\`}"
q="${q//\$/\\\\\$}"
q="${q//%/%%}"
desktop="$prefixo/share/applications/mentoria.desktop"
while IFS= read -r linha; do
    case "$linha" in
        Exec=*) printf 'Exec="%s"\n' "$q" ;;
        TryExec=*) printf 'TryExec=%s\n' "${exe//\\/\\\\}" ;;
        *) printf '%s\n' "$linha" ;;
    esac
done <"$pacote/share/applications/mentoria.desktop" >"$desktop.instalando.$$"
mv -f "$desktop.instalando.$$" "$desktop"
printf '%s\n' "${arquivos[@]}" >"$lista.instalando.$$"
mv -f "$lista.instalando.$$" "$lista"
trap - EXIT
# O menu do sistema acha o .desktop novo sozinho (ele vigia a pasta); sem MimeType, nenhum cache
# (o mimeinfo.cache do update-desktop-database) precisa ser refeito.

# ---- A conferência -----------------------------------------------------------------------------
for f in "$prefixo/bin/mentoria" "$prefixo/bin/mentoria-agente"; do
    if ldd "$f" 2>/dev/null | grep -q 'not found'; then
        die "$f não acha: $(ldd "$f" | grep 'not found' | awk '{ print $1 }' | tr '\n' ' ')"
    fi
done
versao="$("$prefixo/bin/mentoria-agente" --versao)" || die "o mentoria-agente instalado não rodou"
say "Pronto: $versao em $prefixo."
say "Abra o MentorIA pelo menu do sistema ou por $prefixo/bin/mentoria."
case ":$PATH:" in
    *":$prefixo/bin:"*) ;;
    *) say "O $prefixo/bin não está no PATH: o agente de IA chama $prefixo/bin/mentoria-agente." ;;
esac
