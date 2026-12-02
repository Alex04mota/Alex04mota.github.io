let tokenQRActual = "";
let esAdmin = false;
let credencialesAdmin = { usuario: "", password: "" };

const ACTIVIDADES_POR_HERRAMIENTA = {
  "PLC": [
    "Identificar entradas y salidas",
    "Enclavamiento de motor",
    "Secuencia con temporizador"
  ],
  "Fuente de alimentacion": [
    "Medicion de tension",
    "Verificacion de salida",
    "Regulacion de voltaje"
  ],
  "Cable de programacion": [
    "Prueba de continuidad",
    "Identificacion de conductores",
    "Comunicacion PLC-PC"
  ],
  "Multimetro": [
    "Medir voltaje DC",
    "Prueba de continuidad",
    "Medir resistencia",
    "Identificar componentes"
  ]
};

async function sincronizarReloj() {
  const estado = document.getElementById("estadoReloj");
  estado.textContent = "Sincronizando reloj...";
  try {
    const ahora = new Date();
    const epoch = Math.floor((Date.now() - ahora.getTimezoneOffset() * 60000) / 1000);
    const r = await fetch(`/ajustar-reloj?epoch=${epoch}`, { cache: "no-store" });
    const msg = await r.text();
    if (!r.ok) throw new Error(msg);
    estado.textContent = msg;
  } catch (e) {
    estado.textContent = "Error al sincronizar: " + e.message;
  }
}

async function cargarClases() {
  const select = document.getElementById("selectClase");
  try {
    const r = await fetch("/clases", { cache: "no-store" });
    const clases = await r.json();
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

function mostrarVistaAlumno(idVista) {
  ["vista-clase", "vista-rfid", "vista-qr", "vista-autorizado", "vista-denegado"].forEach((id) => {
    const el = document.getElementById(id);
    if (el) el.classList.toggle("oculto", id !== idVista);
  });
}

async function accionRuta(ruta) {
  try {
    const r = await fetch(ruta, { cache: "no-store" });
    const texto = await r.text();
    if (!r.ok) {
      alert(texto);
      return;
    }
    await actualizarEstado();
  } catch (e) {
    console.error(e);
  }
}

async function abrirPuertaAlumno() {
  const caja = document.getElementById("mensajePuerta");
  try {
    const r = await fetch("/abrir-puerta", { method: "POST", cache: "no-store" });
    const msg = await r.text();
    caja.classList.remove("oculto");
    caja.textContent = msg;
    await actualizarEstado();
  } catch (e) {
    caja.classList.remove("oculto");
    caja.textContent = "Error al solicitar apertura de puerta.";
  }
}

function renderInventario(inventario) {
  const cont = document.getElementById("lista-inventario");
  if (!cont) return;
  cont.innerHTML = "";

  inventario.forEach((item) => {
    const div = document.createElement("div");
    div.className = "item";
    const acts = ACTIVIDADES_POR_HERRAMIENTA[item.nombre] || ["Uso general de laboratorio"];
    const optionsHtml = acts.map((a, idx) => `<option value="${idx}">${a}</option>`).join("");

    div.innerHTML = `
      <h3>${item.nombre}</h3>
      <div class="cantidad">${item.cantidad} disponibles</div>
      ${
        item.cantidad > 0
          ? `<form onsubmit="return solicitarPrestamo(event, this)">
               <input type="hidden" name="indice" value="${item.id}">
               <label>Actividad</label>
               <select name="actividad">${optionsHtml}</select>
               <button type="submit" class="verde">Solicitar préstamo</button>
             </form>`
          : `<p>Sin existencias disponibles.</p>`
      }
    `;
    cont.appendChild(div);
  });
}

async function solicitarPrestamo(ev, form) {
  ev.preventDefault();
  const params = new URLSearchParams(new FormData(form));
  const r = await fetch("/prestar-material", {
    method: "POST",
    headers: { "Content-Type": "application/x-www-form-urlencoded" },
    body: params.toString()
  });
  const msg = await r.text();
  if (!r.ok) {
    alert(msg);
    return false;
  }
  await actualizarEstado();
  return false;
}

async function devolverMaterial(id) {
  const condicion = prompt("Condición del material ('bueno' o 'danado'):", "bueno");
  if (!condicion) return;
  const condNormalizada = condicion.trim().toLowerCase();
  let desc = "Material devuelto en buenas condiciones.";

  if (condNormalizada === "danado") {
    desc = prompt("Describe el daño o faltante (mínimo 5 caracteres):") || "";
    if (desc.trim().length < 5) {
      alert("Describe el daño con al menos 5 caracteres.");
      return;
    }
  } else if (condNormalizada !== "bueno") {
    alert("Condición inválida. Escribe 'bueno' o 'danado'.");
    return;
  }

  const params = new URLSearchParams({
    id: String(id),
    condicion: condNormalizada,
    descripcion: desc.trim()
  });
  const r = await fetch("/devolver-material", {
    method: "POST",
    headers: { "Content-Type": "application/x-www-form-urlencoded" },
    body: params.toString()
  });
  const msg = await r.text();
  if (!r.ok) {
    alert(msg);
    return;
  }
  await actualizarEstado();
}

function renderMisPrestamos(prestamos) {
  const tbody = document.getElementById("mis-prestamos");
  if (!tbody) return;
  tbody.innerHTML = "";

  if (!prestamos.length) {
    tbody.innerHTML = "<tr><td colspan='5'>No tienes préstamos registrados.</td></tr>";
    return;
  }

  prestamos.forEach((p) => {
    const tr = document.createElement("tr");
    const accion = p.estado === "ACTIVO"
      ? `<button type="button" class="boton-pequeno verde" onclick="devolverMaterial(${p.id})">Registrar devolución</button>`
      : p.estado;
    tr.innerHTML = `
      <td>${p.id}</td>
      <td>${p.herramienta}</td>
      <td>${p.actividad}</td>
      <td>${p.estado}</td>
      <td>${accion}</td>
    `;
    tbody.appendChild(tr);
  });
}

async function actualizarEstado() {
  if (esAdmin) return;
  try {
    const r = await fetch("/estado", { cache: "no-store" });
    const d = await r.json();

    if (d.claseSeleccionada === -1) {
      tokenQRActual = "";
      mostrarVistaAlumno("vista-clase");
    } else if (d.esperandoTarjeta) {
      document.getElementById("rfid-clase").textContent = d.claseNombre;
      mostrarVistaAlumno("vista-rfid");
    } else if (d.esperandoQR) {
      document.getElementById("qr-alumno").textContent = d.alumno;
      document.getElementById("qr-control").textContent = d.control;
      document.getElementById("qr-clase").textContent = d.claseNombre;
      document.getElementById("mensajeQR").textContent = d.mensaje;

      if (d.tokenQR && d.tokenQR !== tokenQRActual) {
        tokenQRActual = d.tokenQR;
        document.getElementById("qr-imagen").src = `/qr.svg?v=${encodeURIComponent(tokenQRActual)}`;
      }
      mostrarVistaAlumno("vista-qr");
    } else if (d.autorizado) {
      document.getElementById("aut-alumno").textContent = d.alumno;
      document.getElementById("aut-control").textContent = d.control;
      document.getElementById("aut-clase").textContent = d.claseNombre;
      document.getElementById("estadoPuerta").textContent = d.electroimanAbierto
        ? "Puerta liberada temporalmente."
        : "Puerta bloqueada.";
      renderInventario(d.inventario || []);
      renderMisPrestamos(d.misPrestamos || []);
      mostrarVistaAlumno("vista-autorizado");
    } else if (d.tarjetaDetectada) {
      document.getElementById("mensajeDenegado").textContent = d.mensaje;
      mostrarVistaAlumno("vista-denegado");
    }
  } catch (e) {
    // Reintentar en el siguiente ciclo
  }
}

async function cargarDatosAdmin() {
  if (!esAdmin) return;
  const qs = new URLSearchParams(credencialesAdmin).toString();
  const r = await fetch(`/admin/datos?${qs}`, { cache: "no-store" });
  if (!r.ok) return;
  const data = await r.json();

  const tbPrestamos = document.getElementById("admin-prestamos");
  tbPrestamos.innerHTML = "";
  (data.prestamos || []).forEach((p) => {
    tbPrestamos.innerHTML += `
      <tr>
        <td>${p.id}</td><td>${p.alumno}</td><td>${p.control}</td>
        <td>${p.herramienta}</td><td>${p.clase}</td><td>${p.actividad}</td>
        <td>${p.estado}</td><td>${p.plazoDias} d</td><td>${p.descripcionDano}</td>
      </tr>`;
  });

  const tbSalidas = document.getElementById("admin-salidas");
  tbSalidas.innerHTML = "";
  (data.salidas || []).forEach((s) => {
    tbSalidas.innerHTML += `
      <tr>
        <td>${s.tipo}</td><td>${s.alumno}</td><td>${s.control}</td>
        <td>${s.clase}</td><td>${s.detalle}</td>
      </tr>`;
  });

  document.getElementById("admin-responsabilidades").textContent =
    "RESPONSABILIDADES:\n" + (data.responsabilidades || "Sin registros");
  document.getElementById("admin-historial").textContent =
    "HISTORIAL:\n" + (data.historial || "Sin registros");
}

function activarModoAdmin(activo) {
  esAdmin = activo;
  document.getElementById("vista-admin").classList.toggle("oculto", !activo);
  document.getElementById("vista-alumno").classList.toggle("oculto", activo);
  document.getElementById("panel-login-admin").classList.add("oculto");
  document.getElementById("btnAbrirLoginAdmin").classList.toggle("oculto", activo);
  document.getElementById("btnCerrarAdmin").classList.toggle("oculto", !activo);
  if (activo) cargarDatosAdmin();
  else actualizarEstado();
}

document.addEventListener("DOMContentLoaded", () => {
  document.getElementById("sincronizarReloj").addEventListener("click", sincronizarReloj);
  document.getElementById("btnAbrirPuerta").addEventListener("click", abrirPuertaAlumno);

  document.getElementById("btnAbrirLoginAdmin").addEventListener("click", () => {
    document.getElementById("panel-login-admin").classList.remove("oculto");
    document.getElementById("errorAdmin").classList.add("oculto");
  });

  document.getElementById("btnCancelarLoginAdmin").addEventListener("click", () => {
    document.getElementById("panel-login-admin").classList.add("oculto");
  });

  document.getElementById("btnCerrarAdmin").addEventListener("click", () => {
    credencialesAdmin = { usuario: "", password: "" };
    activarModoAdmin(false);
  });

  document.getElementById("btnRefrescarAdmin").addEventListener("click", cargarDatosAdmin);

  document.getElementById("formLoginAdmin").addEventListener("submit", async (e) => {
    e.preventDefault();
    const usuario = document.getElementById("adminUsuario").value.trim();
    const password = document.getElementById("adminPassword").value;
    const r = await fetch("/admin/login", {
      method: "POST",
      headers: { "Content-Type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({ usuario, password }).toString()
    });
    if (!r.ok) {
      const err = document.getElementById("errorAdmin");
      err.textContent = "Usuario o contraseña incorrectos.";
      err.classList.remove("oculto");
      return;
    }
    credencialesAdmin = { usuario, password };
    activarModoAdmin(true);
  });

  document.getElementById("formClase").addEventListener("submit", async (e) => {
    e.preventDefault();
    const claseId = document.getElementById("selectClase").value;
    await accionRuta(`/seleccionar?clase=${encodeURIComponent(claseId)}`);
  });

  sincronizarReloj();
  cargarClases();
  actualizarEstado();
  setInterval(actualizarEstado, 600);
});
