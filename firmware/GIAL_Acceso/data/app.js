let tokenQRActual = "";

async function sincronizarReloj() {
  const estado = document.getElementById("estadoReloj");
  estado.textContent = "Sincronizando reloj...";
  try {
    const ahora = new Date();
    const epoch = Math.floor((Date.now() - ahora.getTimezoneOffset() * 60000) / 1000);
    const respuesta = await fetch(`/ajustar-reloj?epoch=${epoch}`, { cache: "no-store" });
    const mensaje = await respuesta.text();
    if (!respuesta.ok) throw new Error(mensaje);
    estado.textContent = mensaje;
  } catch (error) {
    estado.textContent = "Error al sincronizar: " + error.message;
  }
}

async function cargarClases() {
  const select = document.getElementById("selectClase");
  try {
    const respuesta = await fetch("/clases", { cache: "no-store" });
    const clases = await respuesta.json();
    select.innerHTML = "";
    clases.forEach((c) => {
      const opt = document.createElement("option");
      opt.value = c.id;
      opt.textContent = `${c.nombre} (${c.horario})`;
      select.appendChild(opt);
    });
  } catch (e) {
    select.innerHTML = "<option value=''>Error al cargar clases</option>";
  }
}

function mostrarVista(idVista) {
  const vistas = [
    "vista-clase",
    "vista-rfid",
    "vista-qr",
    "vista-autorizado",
    "vista-denegado"
  ];
  vistas.forEach((id) => {
    const el = document.getElementById(id);
    if (el) el.classList.toggle("oculto", id !== idVista);
  });
}

async function accionRuta(ruta) {
  try {
    const respuesta = await fetch(ruta, { cache: "no-store" });
    if (!respuesta.ok) {
      const msg = await respuesta.text();
      alert(msg);
      return;
    }
    await actualizarEstado();
  } catch (e) {
    console.error(e);
  }
}

async function actualizarEstado() {
  try {
    const respuesta = await fetch("/estado", { cache: "no-store" });
    const d = await respuesta.json();

    if (d.claseSeleccionada === -1) {
      tokenQRActual = "";
      mostrarVista("vista-clase");
    } else if (d.esperandoTarjeta) {
      document.getElementById("rfid-clase").textContent = d.claseNombre;
      mostrarVista("vista-rfid");
    } else if (d.esperandoQR) {
      document.getElementById("qr-alumno").textContent = d.alumno;
      document.getElementById("qr-control").textContent = d.control;
      document.getElementById("qr-clase").textContent = d.claseNombre;
      document.getElementById("mensajeQR").textContent = d.mensaje;

      if (d.tokenQR && d.tokenQR !== tokenQRActual) {
        tokenQRActual = d.tokenQR;
        document.getElementById("qr-imagen").src = `/qr.svg?v=${encodeURIComponent(tokenQRActual)}`;
      }
      mostrarVista("vista-qr");
    } else if (d.autorizado) {
      document.getElementById("aut-alumno").textContent = d.alumno;
      document.getElementById("aut-control").textContent = d.control;
      document.getElementById("aut-clase").textContent = d.claseNombre;
      document.getElementById("estadoPuerta").textContent = d.electroimanAbierto
        ? "Puerta liberada temporalmente."
        : "Puerta bloqueada nuevamente.";
      mostrarVista("vista-autorizado");
    } else if (d.tarjetaDetectada) {
      document.getElementById("mensajeDenegado").textContent = d.mensaje;
      mostrarVista("vista-denegado");
    }
  } catch (e) {
    // Reintentar en el siguiente ciclo
  }
}

document.addEventListener("DOMContentLoaded", () => {
  document.getElementById("sincronizarReloj").addEventListener("click", sincronizarReloj);

  document.getElementById("formClase").addEventListener("submit", async (e) => {
    e.preventDefault();
    const claseId = document.getElementById("selectClase").value;
    await accionRuta(`/seleccionar?clase=${encodeURIComponent(claseId)}`);
  });

  sincronizarReloj();
  cargarClases();
  actualizarEstado();
  setInterval(actualizarEstado, 500);
});
