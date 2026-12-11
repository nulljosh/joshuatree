// external.html's deferred script: it runs once the whole page is parsed, so the footer is there
document.querySelector("footer").textContent = "Deferred script saw " + document.querySelectorAll(".card").length + " cards.";
