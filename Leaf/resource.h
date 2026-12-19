#pragma once

// Recursos embutidos no executavel.
// O FFmpeg completo viaja dentro do .exe (como o OBS faz com as DLLs dele)
// e e extraido para %LOCALAPPDATA%\Leaf na primeira execucao.
#define IDR_FFMPEG 101

// Icone do aplicativo: janela, barra de tarefas, bandeja e o proprio .exe.
#define IDI_APP_ICON 102

// Identifica a versao do FFmpeg embutido. Quando este valor muda, o app
// reextrai a copia local mesmo que o arquivo antigo ainda exista.
#define LEAF_FFMPEG_BUNDLE L"ffmpeg-9.1-essentials-2026-12"
