
#ifndef GIAL_TIPOS_H
#define GIAL_TIPOS_H

#include <Arduino.h>

// ESTRUCTURA DE ALUMNOS

struct Estudiante {

  String nombre;

  String control;

  String uid;

};

// ESTRUCTURA DE CLASES

struct Clase {

  String nombre;

  String aula;

  int dia;

  int horaInicio;

  int minutoInicio;

  int horaFin;

  int minutoFin;

};

#endif
