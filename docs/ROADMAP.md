# Roadmap

Ordem: primeiro desempenho e fidelidade ao original, depois as melhorias. Toda melhoria nasce **desligada ou configurável**,
para o modo original continuar existindo.

## 0. Fidelidade (em andamento)

O que falta está em [STATUS.md](STATUS.md).

## 1. Teclado configurável

- Já existe: `src/common/keyboard.cpp`, com teclas trocáveis no `settings.toml`.
- Falta: tela para remapear dentro do jogo, mouse, ícones de tecla no lugar dos botões do Xbox, direção gradual (hoje a
  tecla vira o volante todo de uma vez).

## 2. Configurações embutidas no jogo

- Hoje: painel do SDK em ImGui (F10, `sdk/runtime/app/panel.cpp`), por cima do jogo.
- Plano: uma entrada própria no menu Options do jogo, com a fonte e os sons dele. É preciso mapear o sistema de menus
  (o texto passa por `banks.dat`). Todo ajuste deve passar por `app::Settings`, para o painel e o menu usarem os mesmos dados.

## 3. FPS interpolado (60+)

- O jogo é de passo fixo: `0x534770` = 1 liga o modo, `0x4B2D58` = 1/30 é o passo, `0x20B6F0` atualiza o relógio do quadro e
  `0x2D27C0` pede o intervalo de 2 vblanks (`0x422CDC` = `0x80000002`).
- **Não** basta mudar o passo para 1/60: física, IA e replays podem depender dele.
- Plano: manter a simulação a 30 e desenhar quadros intermediários, interpolando as matrizes de câmera, carros e objetos entre
  dois passos. `app::Pace(blanks)` já separa o ritmo do jogo do limite de FPS, e `gpu/render_hooks.h` dá acesso aos draws.
- Folga medida: cerca de 4,5 ms de trabalho por quadro de 33,3 ms na corrida.
- Cuidado: cortes de câmera, HUD, partículas e o motion blur do jogo não devem ser interpolados às cegas.

## 4. Resoluções maiores e ultrawide

- Já existe: resolução de saída e de render acima da original, e 16:9 nativo do jogo.
- Falta: ultrawide de verdade (`GameInfo::frame_aspect`), que exige ajustar projeção, descarte de objetos fora da câmera e
  posição do HUD. Os alvos de efeitos do jogo têm tamanho fixo (por exemplo 360x240) e precisam escalar junto.

## 5. Texturas customizadas

- Já existe no SDK: extração e substituição por PNG/DDS (`textures\dumps`, `textures\replacement`). Ainda não testado com este jogo.
- Falta: pacotes com prioridade, recarga em tempo real e nomes legíveis a partir dos arquivos do jogo.

## 6. Gráficos

Tudo configurável em tempo real, sobre `gpu/render_hooks.h`:

- Primeiro separar os efeitos do próprio jogo (bloom, motion blur, luz projetada, reflexos do asfalto) para poder ligar, desligar e
  melhorar cada um. O quadro inteiro já pode ser capturado com F3.
- Depois: iluminação por pixel, sombras, neblina, profundidade de campo, reflexos em tela, light trails.
- DLSS e FSR: precisam de vetores de movimento, os mesmos dados da interpolação. Fazer depois do item 3.
- Ray tracing: só em D3D12 e Vulkan, com a geometria da cidade enviada ao renderizador. O item mais caro da lista.

## 7. Multiplayer

- O jogo tem system link e Xbox Live. O SDK já implementa a rede do Xbox (`sdk/runtime/xdk/xnet.cpp`) e aceita `--instance N` para
  testar duas cópias no mesmo PC.
- Ordem: system link local, depois IP direto, depois um substituto para o Live.

## 8. Mods

- Os arquivos ficam em `assets_x.dat*`, formato "Dave" (veja `tools/dave.py`). O jogo os lê por uma camada própria, que é onde uma
  pasta `mods/` deve entrar: arquivo solto com o mesmo caminho vence o do `.dat`.
- Isso também é a base da compatibilidade com mods de `.hostfs`, que são arquivos soltos. Mods feitos para PS2 ou PSP só servem se o
  formato for o mesmo do Xbox; modelos e texturas em geral não são.
