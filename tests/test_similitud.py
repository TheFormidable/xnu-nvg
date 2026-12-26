import importlib.util
import pathlib
import unittest

_RUTA = pathlib.Path(__file__).parent.parent / "tools/reescritura/similitud.py"
_spec = importlib.util.spec_from_file_location("similitud", _RUTA)
similitud = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(similitud)

VIEJO = """
/* aviso */
int suma(const int *v, int n) {
    int total = 0;
    for (int i = 0; i < n; i++) total += v[i];
    return total;
}
"""


class Similitud(unittest.TestCase):
    def test_copia_con_otro_formato_y_comentarios_es_total(self):
        nuevo = VIEJO.replace("/* aviso */", "// otro").replace("    ", "\t")
        self.assertEqual(similitud.comparar(nuevo, [VIEJO]).literal, 100.0)

    def test_renombrar_no_engana_a_la_estructural(self):
        nuevo = VIEJO.replace("total", "acc").replace("suma", "f").replace("v[", "p[").replace("*v", "*p")
        r = similitud.comparar(nuevo, [VIEJO])
        self.assertLess(r.literal, 50.0)
        self.assertEqual(r.estructural, 100.0)

    def test_codigo_distinto_no_coincide(self):
        nuevo = "double media(struct datos d) { return d.n ? d.suma / d.n : 0.0; }"
        r = similitud.comparar(nuevo, [VIEJO])
        self.assertEqual((r.literal, r.estructural, r.lineas), (0.0, 0.0, []))

    def test_lineas_que_coinciden_son_del_nuevo(self):
        r = similitud.comparar("int propio;\n" + VIEJO, [VIEJO])
        self.assertNotIn(1, r.lineas)
        self.assertIn(6, r.lineas)


if __name__ == "__main__":
    unittest.main()
