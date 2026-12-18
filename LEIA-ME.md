# Meia Noite Pausa (VST3)

Medidor de saúde auditiva para quem passa horas mixando. Fica no fim do master e acompanha quanto som chega aos seus ouvidos ao longo do dia: dose diária no critério NIOSH, nível em dBA com a faixa ideal de mix, tempo restante no volume atual e lembrete de pausa.

O áudio passa **intacto** (bit a bit, latência zero). O plugin só mede.

Parte da coleção de plugins Meia Noite, com o kit visual MNKit (pasta `MNKit`).

## Baixar

https://github.com/Mmvlp94/meia-noite-pausa/releases/latest/download/MeiaNoitePausa-VST3-Windows.zip

## Instalar (Windows)

1. Extraia o zip. Dentro dele está a pasta `Meia Noite Pausa.vst3`.
2. Copie essa pasta inteira para `C:\Program Files\Common Files\VST3`.
3. Na DAW, reescaneie os plugins. Ele aparece como efeito de análise, em "Meia Noite Producoes".
4. Coloque **um** Pausa no **último slot do master**.

## Calibrar (uma vez por sala ou fone)

Sem calibração, os números são uma estimativa. Para valerem de verdade:

1. Instale no celular um decibelímetro em dBA (por exemplo, o app NIOSH SLM).
2. **Abaixe o volume dos monitores** e clique em **CALIBRAR**. O plugin toca um ruído rosa a −20 dBFS (ele entra suave, em 2 s).
3. Suba o volume dos monitores até onde você costuma mixar.
4. Meça com o celular na sua posição de escuta, na altura da cabeça, em dBA com resposta lenta.
5. Gire o knob **CALIBRAÇÃO** até o valor lido e clique em **PARAR RUÍDO**.

Se mudar o volume dos monitores depois disso, a calibração deixa de valer: marque a posição do botão de volume ou recalibre.

## O que cada número significa

- **Dose do dia**: 100% = 85 dBA por 8 h (critério NIOSH). Cada +3 dB corta o tempo permitido pela metade: 88 dBA = 4 h, 91 dBA = 2 h, 94 dBA = 1 h.
- **Nível agora**: dBA com constante lenta (1 s). O traço creme na barra é a média do último minuto.
- **Faixa ideal de mix**: 73 a 83 dBA. Mixar mais alto engana o ouvido e cansa mais rápido.
- **Tempo restante**: quanto tempo falta para 100% se você continuar no volume do último minuto.
- **Sem pausa há**: tempo de escuta contínua. Cinco minutos de silêncio contam como pausa automaticamente, e o botão **FIZ UMA PAUSA** registra uma na hora.
- **Escuta hoje**: tempo total com som acima de 45 dBA.

A dose fica salva no PC (`%APPDATA%\Meia Noite Producoes\Pausa\estado.xml`) e continua entre projetos e sessões. Ela zera sozinha depois de 8 h sem escuta, ou com **ZERAR DIA** (clique duas vezes para confirmar).

## Limitações

- Mede só o que passa pela DAW. Música no celular, YouTube ou show não entram na conta.
- Com várias instâncias abertas, só uma mede por vez, para não contar em dobro.
- Não é um equipamento médico nem substitui um decibelímetro certificado. É uma ferramenta de hábito.

## Observações

- Este projeto usa o JUCE com licença AGPLv3, por isso o repositório precisa ser público. Para vender o plugin ou fechar o código, é preciso uma licença paga do JUCE.
- O plugin já inclui o runtime do Visual C++, então não precisa instalar nada extra no PC.
