# KeyFinder (version 0.1, sin probar)

## Compilar gratis en GitHub
1. Crea una cuenta en github.com y un repositorio nuevo.
2. Sube CMakeLists.txt y la carpeta Source.
3. Con "Add file > Create new file", escribe como nombre .github/workflows/build.yml y pega el contenido de ese archivo.
4. Abre la pestana Actions, espera a que termine y descarga KeyFinder-Windows o KeyFinder-macOS.

## Instalar
- Windows: copia la carpeta KeyFinder.vst3 en C:\Program Files\Common Files\VST3
- Mac: copiala en /Library/Audio/Plug-Ins/VST3 y ejecuta: xattr -cr /Library/Audio/Plug-Ins/VST3/KeyFinder.vst3
- FL Studio: Options > Manage plugins > Find installed plugins

## Usar
Ponlo en el Master, pulsa "Carpeta..." y reproduce la cancion. Clic para escuchar, arrastra para usar.
Los samples deben llevar la tonalidad en el nombre (ej. Piano_Cm.wav).
