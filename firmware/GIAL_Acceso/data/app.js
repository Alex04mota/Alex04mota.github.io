let tokenQRActual = "";
let esAdmin = false;
let credencialesAdmin = { usuario: "", password: "" };
let estadoActualAlumno = null;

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

function calcularPlazoDias(herramienta) {
  if (herramienta === "Cable de programacion") return 15;
  if (herramienta === "Fuente de alimentacion") return 20;
  return 30; // PLC o Multimetro (rango de 15 a 30 días)
}

async function comprimirFotoJPEG(archivo) {
  const bmp = await createImageBitmap(archivo);
  const maxLado = 900;
  const escala = Math.min(1, maxLado / Math.max(bmp.width, bmp.height));
  const canvas = document.createElement("canvas");
  canvas.width = Math.max(1, Math.round(bmp.width * escala));
  canvas.height = Math.max(1, Math.round(bmp.height * escala));
  const ctx = canvas.getContext("2d");
  ctx.drawImage(bmp, 0, 0, canvas.width, canvas.height);

  const blob = await new Promise((resolve) => canvas.toBlob(resolve, "image/jpeg", 0.65));
  if (!blob) throw new Error("No se pudo comprimir la fotografía.");
  if (blob.size > 180 * 1024) {
    throw new Error("La fotografía supera el límite de 180 KB. Intenta con otra toma.");
  }
  return new File([blob], "evidencia.jpg", { type: "image/jpeg" });
}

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

  // Evita re-renderizar si el usuario ya seleccionó un archivo en un input
  const inputActivo = cont.querySelector("input[type='file']");
  if (inputActivo && inputActivo.files && inputActivo.files.length > 0) return;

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
          ? `<form onsubmit="return solicitarPrestamoConFoto(event, this)">
               <input type="hidden" name="indice" value="${item.id}">
               <label>Actividad a realizar</label>
               <select name="actividad">${optionsHtml}</select>
               <label>Foto del material al solicitarlo (obligatoria)</label>
               <input type="file" name="foto" accept="image/*" capture="environment" required>
               <button type="submit" class="verde">Subir foto y solicitar préstamo</button>
             </form>`
          : `<p>Sin existencias disponibles.</p>`
      }
    `;
    cont.appendChild(div);
  });
}

async function solicitarPrestamoConFoto(ev, form) {
  ev.preventDefault();
  const fileInput = form.querySelector("input[type='file']");
  if (!fileInput || !fileInput.files.length) {
    alert("Debes tomar o seleccionar una fotografía del material.");
    return false;
  }

  try {
    const fotoComprimida = await comprimirFotoJPEG(fileInput.files[0]);
    const fd = new FormData();
    fd.append("indice", form.querySelector("[name='indice']").value);
    fd.append("actividad", form.querySelector("[name='actividad']").value);
    fd.append("foto", fotoComprimida, "evidencia.jpg");

    const r = await fetch("/fotoPrestamo", { method: "POST", body: fd });
    const msg = await r.text();
    if (!r.ok) {
      alert(msg);
      return false;
    }
    form.reset();
    await actualizarEstado();
  } catch (err) {
    alert(err.message);
  }
  return false;
}

function abrirResponsiva(idPrestamo, herramienta) {
  const plazo = calcularPlazoDias(herramienta);
  document.getElementById("resp-id").value = String(idPrestamo);
  document.getElementById("resp-plazo").value = String(plazo);
  document.getElementById("resp-nombre").value = estadoActualAlumno?.alumno || "";
  document.getElementById("resp-control").value = estadoActualAlumno?.control || "";
  document.getElementById("resp-material").value = herramienta;
  document.getElementById("resp-plazo-texto").value = `${plazo} días naturales (rango permitido: 15 a 30 días)`;
  document.getElementById("resp-descripcion").value = "";
  document.getElementById("resp-foto").value = "";
  document.getElementById("resp-acepto").checked = false;
  document.getElementById("texto-compromiso-responsiva").textContent =
    `Yo, ${estadoActualAlumno?.alumno || "el alumno"} (Control: ${estadoActualAlumno?.control || ""}), reconozco que el material "${herramienta}" presenta daños o faltantes al momento de su devolución y me comprometo a devolverlo o reponerlo en un plazo de ${plazo} días naturales (dentro del margen de 15 a 30 días).`;

  const modal = document.getElementById("modal-responsiva");
  modal.classList.remove("oculto");
  modal.scrollIntoView({ behavior: "smooth" });
}

function cerrarResponsiva() {
  document.getElementById("modal-responsiva").classList.add("oculto");
}

async function enviarDevolucionConResponsiva(ev, form) {
  ev.preventDefault();
  const fileInput = document.getElementById("resp-foto");
  if (!fileInput || !fileInput.files.length) {
    alert("Debes adjuntar la fotografía de devolución.");
    return false;
  }

  try {
    const fotoComprimida = await comprimirFotoJPEG(fileInput.files[0]);
    const fd = new FormData();
    fd.append("id", document.getElementById("resp-id").value);
    fd.append("condicion", "danado");
    fd.append("plazoDias", document.getElementById("resp-plazo").value);
    fd.append("nombreResponsiva", document.getElementById("resp-nombre").value.trim());
    fd.append("controlResponsiva", document.getElementById("resp-control").value.trim());
    fd.append("descripcion", document.getElementById("resp-descripcion").value.trim());
    fd.append("acepto", document.getElementById("resp-acepto").checked ? "si" : "no");
    fd.append("foto", fotoComprimida, "evidencia.jpg");

    const r = await fetch("/fotoDevolucion", { method: "POST", body: fd });
    const msg = await r.text();
    if (!r.ok) {
      alert(msg);
      return false;
    }
    cerrarResponsiva();
    await actualizarEstado();
  } catch (err) {
    alert(err.message);
  }
  return false;
}

async function devolverBuenEstado(ev, form) {
  ev.preventDefault();
  const fileInput = form.querySelector("input[type='file']");
  if (!fileInput || !fileInput.files.length) {
    alert("Debes subir una foto del material al devolverlo.");
    return false;
  }

  try {
    const fotoComprimida = await comprimirFotoJPEG(fileInput.files[0]);
    const fd = new FormData();
    fd.append("id", form.querySelector("[name='id']").value);
    fd.append("condicion", "bueno");
    fd.append("descripcion", "Material devuelto en buen estado");
    fd.append("foto", fotoComprimida, "evidencia.jpg");

    const r = await fetch("/fotoDevolucion", { method: "POST", body: fd });
    const msg = await r.text();
    if (!r.ok) {
      alert(msg);
      return false;
    }
    await actualizarEstado();
  } catch (err) {
    alert(err.message);
  }
  return false;
}

function renderMisPrestamos(prestamos) {
  const tbody = document.getElementById("mis-prestamos");
  if (!tbody) return;

  const archivoEnProceso = Array.from(tbody.querySelectorAll("input[type='file']"))
    .some((inp) => inp.files && inp.files.length > 0);
  if (archivoEnProceso) return;

  tbody.innerHTML = "";
  if (!prestamos.length) {
    tbody.innerHTML = "<tr><td colspan='5'>No tienes préstamos registrados.</td></tr>";
    return;
  }

  prestamos.forEach((p) => {
    const tr = document.createElement("tr");
    let accionHtml = p.estado;

    if (p.estado === "ACTIVO") {
      accionHtml = `
        <form onsubmit="return devolverBuenEstado(event, this)">
          <input type="hidden" name="id" value="${p.id}">
          <label>Foto al devolver (obligatoria)</label>
          <input type="file" name="foto" accept="image/*" capture="environment" required>
          <button type="submit" class="boton-pequeno verde">Devolver en buen estado</button>
        </form>
        <button type="button" class="boton-pequeno rojo" onclick="abrirResponsiva(${p.id}, '${p.herramienta.replace(/'/g, "\\'")}')">
          Devolver dañado (llenar responsiva)
        </button>
      `;
    } else if (p.estado === "RESPONSABILIDAD") {
      accionHtml = `Responsiva activa (${p.plazoDias} días)`;
    }

    const linksFoto = [
      p.fotoPrestamo && p.fotoPrestamo !== "-" ? `<a target="_blank" href="/foto?f=${encodeURIComponent(p.fotoPrestamo)}">Foto préstamo</a>` : "",
      p.fotoDevolucion && p.fotoDevolucion !== "-" ? `<a target="_blank" href="/foto?f=${encodeURIComponent(p.fotoDevolucion)}">Foto devolución</a>` : ""
    ].filter(Boolean).join(" | ");

    tr.innerHTML = `
      <td>${p.id}</td>
      <td>${p.herramienta}</td>
      <td>${p.actividad}</td>
      <td>${p.estado}${linksFoto ? `<br>${linksFoto}` : ""}</td>
      <td>${accionHtml}</td>
    `;
    tbody.appendChild(tr);
  });
}

async function actualizarEstado() {
  if (esAdmin) return;
  try {
    const r = await fetch("/estado", { cache: "no-store" });
    const d = await r.json();
    estadoActualAlumno = d;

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
    const fotos = [
      p.fotoPrestamo && p.fotoPrestamo !== "-" ? `<a target="_blank" href="/foto?f=${encodeURIComponent(p.fotoPrestamo)}">Préstamo</a>` : "",
      p.fotoDevolucion && p.fotoDevolucion !== "-" ? `<a target="_blank" href="/foto?f=${encodeURIComponent(p.fotoDevolucion)}">Devolución</a>` : ""
    ].filter(Boolean).join(" / ") || "-";

    tbPrestamos.innerHTML += `
      <tr>
        <td>${p.id}</td><td>${p.alumno}</td><td>${p.control}</td>
        <td>${p.herramienta}</td><td>${p.clase}</td><td>${p.actividad}</td>
        <td>${p.estado}</td><td>${p.plazoDias} d</td><td>${p.descripcionDano}</td>
        <td>${fotos}</td>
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
    "RESPONSIVAS:\n" + (data.responsabilidades || "Sin registros");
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
  setInterval(actualizarEstado, 1200);
});
