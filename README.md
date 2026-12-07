# DirtMenu — Dirt Town Mod Menu

Menú sandbox para **Dirt Town**. Dinero, vehículos, materiales, agua y herramientas de terreno dentro de la partida.

**Versión actual: 0.7.1** · Windows de 64 bits · Abre el menú con **Insert**.

[Descargar DirtMenu 0.7.1](https://github.com/Salakorte/Dirt-town-Mod-menu/raw/refs/heads/main/dist/DirtMenu-0.7.1.zip)

## Instalación

1. Cierra Dirt Town.
2. Descarga y descomprime el ZIP.
3. Copia únicamente **dxgi.dll** a la carpeta donde está **dirttown.exe**.
4. Inicia el juego desde Steam, entra en una partida y pulsa **Insert**.

No necesita ReShade, ModLoader ni un programa externo. La instalación consiste en colocar una DLL en la raíz del juego.

Si el menú muestra **Respaldar partida**, pulsa ese botón antes de editar. Para desinstalar, cierra el juego y retira la DLL de DirtMenu. Si ya tenías otro mod que utiliza dxgi.dll, conserva su copia antes de sustituirlo.

## Funciones

### Vehículos

- Generar nueve tipos: volquete articulado, bulldozer, cargadora grande, camión, excavadora, pitbike, compactador, portacontenedores y trituradora móvil.
- Seleccionar vehículos existentes en un desplegable y consultar su distancia.
- Traer el vehículo seleccionado delante del personaje.
- Ajustar la distancia de colocación entre **6 y 40 metros** y el giro entre **−180° y 180°**.
- Recuperar vehículos, con una opción para devolver el coste de recuperación.

La posición de generación y traslado queda delante de la cámara. Escoge un lugar despejado: el terreno, el agua y las colisiones siguen teniendo efecto sobre los vehículos.

![Menú de vehículos](docs/vehiculos.png)

### Economía y materiales

- Sumar, restar y fijar dinero; mantener un saldo mínimo.
- Crear un montón de arena junto al personaje.
- Seleccionar el material mediante un desplegable y cargar un volquete por volumen o llenarlo.
- Asignar teclas para cargar el volumen elegido y llenar el volquete.

### Terreno y agua

- Pincel continuo: mantén pulsado el botón izquierdo y arrastra para aplicar la herramienta.
- Montones, elevar, bajar, nivelar, suavizar, pintar material, ruido, erosión, aclarar vegetación y limpiar rocas.
- Nivelar conserva la altura del primer punto del arrastre más **Altura relativa**. Con valor **0**, mantiene el nivel inicial. Soltar y volver a pulsar toma una nueva referencia.
- Intervalo de aplicación de **0,08 a 0,5 segundos**, con dureza ajustable.
- Añadir agua y colocar fuentes: hasta **100 m** de profundidad de vertido, **50 m** de radio y **1.000 m³/s** de caudal.
- Botón derecho o **Cancelar** desactiva la herramienta.

Los resultados de erosión, vegetación y rocas dependen de la superficie y de los elementos que haya bajo el pincel.

### Tuberías

- Holograma con las dimensiones y la transformación nativas del tubo.
- Ajustes de giro y masa.
- **Fijar al colocar** mantiene el tubo en la posición prevista. En pendientes se coloca horizontal sobre la cota más alta de su huella; puede quedar espacio bajo parte del tubo.
- **Fijar tubos cercanos** inmoviliza los tubos situados a menos de **20 metros**.
- **Soltar tubos fijados** devuelve la física a los tubos fijados durante la sesión.

**La fijación dura la sesión actual.** Al volver a cargar una partida puedes usar Fijar tubos cercanos. Si desactivas Fijar al colocar, el tubo conserva su física normal y puede rodar por una pendiente.

### Personaje y menú

- Multiplicadores de velocidad para correr y nadar.
- Navegación con el ratón, opacidad ajustable y diagnóstico del perfil.

## Compatibilidad y límites

Comprobado en **Dirt Town 0.1.0**: compilación original **32f1c090b71d** y actualización del 7 de diciembre de 2026 **9b728dc85f75** (Steam build 27184849). El mod verifica el ejecutable antes de activar sus funciones; una actualización del juego puede requerir una actualización del mod.

Las funciones de vehículos, economía y edición general se habilitan en **partida individual**. El agua cooperativa usa un flujo experimental de solicitud manual al anfitrión; los cambios locales de un cliente no se sincronizan automáticamente. En la nueva compilación 9b728dc85f75, las solicitudes cooperativas de agua están desactivadas hasta verificar el nuevo formato de red.

Este paquete contiene DirtMenu. El mod de encofrados se distribuye por separado. Las opciones de DirtTownTrainer todavía no están integradas en esta versión.

## Si el menú no aparece

- Comprueba que has copiado la DLL junto al ejecutable de la copia que estás iniciando.
- Entra en una partida antes de pulsar Insert.
- Cierra y vuelve a abrir el juego después de actualizar la DLL.
- Comprueba la versión del juego y si otro mod utiliza también dxgi.dll.

## Compilar

Necesitas Windows de 64 bits y **Visual Studio 2022 o posterior**, con las herramientas de C++ para escritorio.

```bat
build-native.cmd
```

La compilación genera `build/dxgi.dll` y ejecuta las comprobaciones del lector de guardados. Se incluyen los encabezados de Dear ImGui que corresponden a la interfaz nativa del juego; no hace falta instalar otro cargador.

## Comprobaciones de la versión 0.7.0

Probada en una copia aislada de la compilación indicada. Se generaron y trasladaron los nueve tipos de vehículos del desplegable. También se verificaron los nombres duplicados, el nivelado continuo y tubos fijados a 0°, 45°, −45° y 90° sobre terreno irregular. Compilación y comprobaciones de cabeceras, archivos truncados y versión superadas.

## Créditos

- Proyecto mantenido por **Salakorte**.
- Encabezados de **Dear ImGui**, de Omar Cornut y colaboradores, bajo licencia MIT. Licencia incluida en [`sdk/game-imgui/LICENSE.txt`](sdk/game-imgui/LICENSE.txt).

Mod de la comunidad, sin afiliación con los desarrolladores de Dirt Town. El repositorio no incluye el ejecutable, partidas, archivos de datos ni recursos extraídos del juego.

### Adaptación 0.7.1

Actualizados los accesos a la interfaz, el ratón, la partida, el terreno, los vehículos y las tuberías. Probado dentro de una partida aislada de 9b728dc85f75: clic del ratón, dinero (123.456), carga de 1 m³ en un volquete, generación y traslado de un volquete, elevar y nivelar con pincel continuo, agua y colocación de una tubería con holograma. La interfaz abre y los enlaces nativos responden. Las pruebas cooperativas siguen pendientes.

