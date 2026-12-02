#ifndef GIAL_TIPOS_H
#define GIAL_TIPOS_H

#include <Arduino.h>

struct Estudiante {
  String nombre;
  String control;
  String uid;
};

struct Clase {
  String nombre;
  String laboratorio;
  int dia;
  int horaInicio;
  int minutoInicio;
  int horaFin;
  int minutoFin;
};

struct Prestamo {
  int id;
  String control;
  String alumno;
  String herramienta;
  String clase;
  String actividad;
  String fotoPrestamo;
  String fotoDevolucion;
  String estado;
  int plazoDias;
  String descripcionDano;
};

#endif
