# Haven-io

[![Quality gate](https://raw.githubusercontent.com/sisram-fr/haven-io/badges/quality-gate.svg)](https://sonarqube.sqidram.com/dashboard?id=haven-io&branch=develop)

[English](README.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Nederlands](README.nl.md) · [Italiano](README.it.md) · [Español](README.es.md) · **Português**

O Haven-io é uma gateway doméstica baseada numa placa ESP32 com um rádio SX1276. Controla os seus dispositivos **io-homecontrol**
(estores e janelas de telhado Somfy, Velux…) a partir de uma interface web e do **Home Assistant**, onde aparecem sozinhos (descoberta MQTT).
Tudo fica em casa: sem nuvem, sem conta, a interface funciona sem Internet.

<p align="center"><img src="docs/en/modules/ROOT/images/haven-io-lilygo-t3.jpg" alt="Haven-io numa placa LilyGo T3 V1.6.1 com a antena de 868 MHz, numa pequena caixa com a bateria" width="420"></p>

📖 **Documentação:** https://sisram-fr.github.io/haven-io/ (em inglês e francês)

## Requisitos

**Para o utilizar**
- Uma placa ESP32 com um rádio SX1276 de **868 MHz**: Heltec WiFi LoRa 32 V2, LilyGo T3 V1.6.1 ou LilyGo T3-S3.
- Dispositivos io-homecontrol (estores e janelas 1W) e o seu comando original, para o emparelhamento.
- Home Assistant com um broker MQTT (por exemplo o add-on Mosquitto). Opcional: a interface web funciona sozinha.
- Um cabo USB e um computador para a primeira instalação.

**Para o compilar**
- [PlatformIO](https://platformio.org/) (firmware), Node.js 20.19 ou posterior (interface web e documentação).

## Contribuir

As contribuições são bem-vindas: relatórios de erros, ideias, código, traduções.
As regras e as verificações a executar estão em [CONTRIBUTING.md](CONTRIBUTING.md) (em inglês). O ramo `develop` só aceita alterações através de uma pull request, depois de a CI passar.

1. Reporte um erro ou sugira uma ideia nas [issues](https://github.com/sisram-fr/haven-io/issues).
2. Para uma alteração: faça um fork do repositório, crie um ramo e abra uma pull request.
3. Antes de a enviar, verifique se tudo compila: `pio test -e native && pio run` (a partir da raiz), e `cd web && npm run lint && npm test && npm run build`. As mesmas verificações são executadas automaticamente em cada pull request.
4. Uma alteração visível? Atualize a documentação (em francês **e** em inglês) e adicione uma linha ao [`CHANGELOG.md`](CHANGELOG.md).
5. Nunca ponha uma palavra-passe, chave ou token no código: tudo é público.

As traduções da interface estão em [`web/src/i18n/`](web/src/i18n/) (o inglês é a referência).

## Apoiar o projeto

O Haven-io é gratuito. Se lhe for útil, pode apoiar o seu desenvolvimento no [Ko-fi](https://ko-fi.com/saidlasram) ☕

## Créditos e licença

O Haven-io é um produto da [sqidram](https://github.com/sisram-fr). Baseia-se no trabalho de
[rspaargaren](https://github.com/rspaargaren/iohomecontrol), [djbenbe](https://github.com/djbenbe/miopen.io),
[cridp](https://github.com/cridp/iown-homecontrol-esp32sx1276) e [Velocet](https://github.com/Velocet/iown-homecontrol). Obrigado a eles.

Licença [Apache 2.0](LICENSE) — veja também o [NOTICE](NOTICE.md) e as [licenças de terceiros](THIRD-PARTY-LICENSES.md). Sem ligação à Somfy nem à Velux.
