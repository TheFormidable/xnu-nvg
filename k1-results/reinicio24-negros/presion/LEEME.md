# Presión de memoria simulada (19:46-19:49, kext 57903D40, sin instalar)

notifyutil -p org.WebKit.memoryWarning / lowMemory, con la sonda webkit_fondo y con Strata sin modelo; 3 rondas tapando la
ventana antes del aviso y destapando después. Nada negro. La primera ronda de tapar con la sonda suelta no la volvió a traer
delante; se repitió con la sonda dentro de un .app (pasos s3).
