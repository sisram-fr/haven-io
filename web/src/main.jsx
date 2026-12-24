// haven-io : point d'entrée de l'interface principale.
import { render } from "preact";
import "./styles.css";
import { App } from "./App.jsx";

render(<App />, document.getElementById("app"));
