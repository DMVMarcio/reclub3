# Midnight Club 3: DUB Edition Remix – port nativo para PC

Port não oficial da versão de Xbox original, feito por recompilação estática com o
[Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp): o código do jogo vira C++ e roda nativo em x64.
Nenhum arquivo do jogo faz parte do projeto; ele usa os da sua própria cópia, na pasta `assets`.

- Onde o port está e o que ainda não foi verificado: [docs/STATUS.md](docs/STATUS.md)
- Melhorias planejadas e por onde começar cada uma: [docs/ROADMAP.md](docs/ROADMAP.md)

## Jogar

Rode `out\build\release\MC3.exe`. **F10** abre as configurações do port (tela, resolução, renderizador, MSAA, texturas).
Controles de Xbox, PlayStation e Switch funcionam pelo SDL3.

Teclado padrão (muda na tabela `[keyboard]` do `settings.toml`, ao lado do exe):

| Tecla | Ação | Tecla | Ação |
| --- | --- | --- | --- |
| W / S | acelerar / frear | Setas | direcional |
| A / D | virar | Enter ou Esc | Start |
| Espaço | A | Tab | Back |
| Backspace | B | Ctrl / Shift | preto / branco |
| E / Q | X / Y | F / R | L3 / R3 |
| I J K L | analógico direito | Num 8 / Num 2 | analógico esquerdo, cima / baixo |

**Não aumente a velocidade pelo limite de FPS**: o jogo avança 1/30 s fixo por quadro. O port respeita os 30 quadros que
ele pede ao console; mais FPS sem acelerar o jogo é o item de interpolação do roadmap.

## Compilar

Precisa do Visual Studio 2022 Build Tools (C++ e CMake) e do clang 20, que está em `archives\tools\llvm`.

```powershell
./dev.ps1
```

Gera o código em `generated/` e o exe em `out\build\release`. Do zero levou 265 s em um Ryzen 7 5700X3D; depois de uma mudança, uns 20 s.

## Pastas

| Pasta | O que é |
| --- | --- |
| `assets/` | jogo extraído da ISO (fora do git) |
| `config/game.toml` | endereços das funções do XDK e hooks |
| `src/common/` | dados do jogo, teclado e entrada roteirizada |
| `src/game/` | funções do jogo substituídas |
| `sdk/` | cópia própria do XBE Recomp, com as correções listadas em [docs/STATUS.md](docs/STATUS.md) |
| `tools/` | desmontador, leitor dos `.dat`, testes automáticos |
| `generated/`, `out/` | gerados (fora do git) |

## Ferramentas

- `tools/run.ps1 -Shots 10,30 -Capture 20`: roda, tira fotos da janela e captura um quadro (F3).
- `tools/scenarios.ps1`, `tools/renderers.ps1`: vários roteiros, ou os três renderizadores, ao mesmo tempo.
- `tools/sheet.py saida.png pasta...`: junta as fotos em uma imagem.
- `tools/xdis.py dis|calls|refs|str`: desmonta e procura no `default.xbe`.
- `tools/mem.py last 534770 4b2d48:12`: lê a memória do jogo na última captura.
- `tools/dave.py list|extract`: lista e extrai os `assets_x.dat*`.

Variáveis de ambiente: `MC3_INPUT="12:start 14.5:a 20:right_trigger:5"` (segundo:controle[:duração]), `XBE_PERF=5` (tempo
dos quadros a cada 5 s no log), `XBE_VERBOSE=1` (log completo), `MC3_DEBUG=1` (mensagens de depuração do jogo).
